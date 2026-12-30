#include <pytomlpp/pytomlpp.hpp>
#include <pybind11/stl.h>

PYTOMLPP_PUSH_OPTIMIZATIONS;

namespace {
// These throw error_already_set, not a pybind11 builtin exception: those derive
// from std::runtime_error, which dumps() turns into a TypeError.
int64_t py_int_to_int64(py::handle value) {
  int overflow = 0;
  long long result = PyLong_AsLongLongAndOverflow(value.ptr(), &overflow);
  if (overflow != 0) {
    PyErr_SetString(PyExc_OverflowError,
                    "integer does not fit in a 64-bit signed TOML integer");
    throw py::error_already_set();
  }
  if (result == -1 && PyErr_Occurred())
    throw py::error_already_set();
  return static_cast<int64_t>(result);
}

// toml++ writes any string value containing a line feed as a multi-line string,
// without accounting for TOML dropping a line feed right after the opening
// quotes. Give it an extra one to drop so that the value survives.
// Fixed upstream in toml++ 3.5, so remove this when upgrading.
std::string py_str_to_toml_string(py::handle value) {
  std::string result = value.cast<py::str>();
  if (!result.empty() && result.front() == '\n')
    result.insert(result.begin(), '\n');
  return result;
}

void check_circular_reference(py::handle container,
                              const pytomlpp::container_chain *parent) {
  for (; parent; parent = parent->parent) {
    if (parent->container.is(container)) {
      PyErr_SetString(PyExc_ValueError, "circular reference detected");
      throw py::error_already_set();
    }
  }
}
} // namespace

namespace pytomlpp {
py::list toml_array_to_py_list(toml::array &&a) {
  py::list result(a.size());
  a.for_each([&](size_t index, auto &&val) {
    if constexpr (toml::is_table<decltype(val)>)
      result[index] = toml_table_to_py_dict(std::move(val));
    else if constexpr (toml::is_array<decltype(val)>)
      result[index] = toml_array_to_py_list(std::move(val));
    else
      result[index] = std::move(*val);
  });
  return result;
}

py::dict toml_table_to_py_dict(toml::table &&t) {
  py::dict result;
  t.for_each([&](const toml::key &key, auto &&val) {
    if constexpr (toml::is_table<decltype(val)>)
      result[py::str(key.str())] = toml_table_to_py_dict(std::move(val));
    else if constexpr (toml::is_array<decltype(val)>)
      result[py::str(key.str())] = toml_array_to_py_list(std::move(val));
    else
      result[py::str(key.str())] = std::move(*val);
  });
  return result;
}

toml::array py_list_to_toml_array(const py::list &list,
                                  const container_chain *parent) {
  check_circular_reference(list, parent);
  const container_chain chain{list, parent};
  toml::array arr;

  auto PY_DATETIME_MODULE = py::module::import("datetime");
  auto date_class = PY_DATETIME_MODULE.attr("date");
  auto time_class = PY_DATETIME_MODULE.attr("time");
  auto datetime_class = PY_DATETIME_MODULE.attr("datetime");

  for (auto &&it : list) {
    if (py::isinstance<py::str>(it)) {
      std::string string_value = py_str_to_toml_string(it);
      arr.push_back(std::move(string_value));
    } else if (py::isinstance<py::bool_>(it)) {
      // bool is a subclass of int in Python, so test bool before int.
      bool bool_value = it.cast<py::bool_>();
      arr.push_back(bool_value);
    } else if (py::isinstance<py::int_>(it)) {
      int64_t int_value = py_int_to_int64(it);
      arr.push_back(int_value);
    } else if (py::isinstance<py::float_>(it)) {
      double float_value = it.cast<py::float_>();
      arr.push_back(float_value);
    } else if (py::isinstance<py::dict>(it)) {
      toml::table t = py_dict_to_toml_table(it.cast<py::dict>(), &chain);
      arr.push_back(std::move(t));
    } else if (py::isinstance<py::list>(it)) {
      toml::array a = py_list_to_toml_array(it.cast<py::list>(), &chain);
      arr.push_back(std::move(a));
    } else if (py::isinstance(it, datetime_class)) {
      // Order matters here.
      // isinstance(datetime_obj, datetime) --> true
      // isinstance(datetime_obj, date) --> true as well
      // so we need to test datetime first then date.
      toml::date_time date_time_value = it.cast<toml::date_time>();
      arr.push_back(date_time_value);
    } else if (py::isinstance(it, date_class)) {
      toml::date date_value = it.cast<toml::date>();
      arr.push_back(date_value);
    } else if (py::isinstance(it, time_class)) {
      toml::time time_value = it.cast<toml::time>();
      arr.push_back(time_value);
    } else {
      throw py::type_error(
          py::str("not a valid type for conversion {}").format(it));
    }
  }
  return arr;
}

toml::table py_dict_to_toml_table(const py::dict &object,
                                  const container_chain *parent) {
  check_circular_reference(object, parent);
  const container_chain chain{object, parent};
  toml::table t;

  auto PY_DATETIME_MODULE = py::module::import("datetime");
  auto date_class = PY_DATETIME_MODULE.attr("date");
  auto time_class = PY_DATETIME_MODULE.attr("time");
  auto datetime_class = PY_DATETIME_MODULE.attr("datetime");

  for (auto &&it : object) {
    auto key = it.first;
    auto value = it.second;

    if (!py::isinstance<py::str>(key))
      throw py::type_error("key must be a string...");

    std::string key_string = std::string(py::str(key));
    bool insert_ok = true;
    if (py::isinstance<py::bool_>(value)) {
      bool bool_value = value.cast<py::bool_>();
      auto insert = t.insert_or_assign(std::move(key_string), bool_value);
      insert_ok = insert.second;
    } else if (py::isinstance<py::int_>(value)) {
      int64_t int_value = py_int_to_int64(value);
      auto insert = t.insert_or_assign(std::move(key_string), int_value);
      insert_ok = insert.second;
    } else if (py::isinstance<py::float_>(value)) {
      double float_value = value.cast<py::float_>();
      auto insert = t.insert_or_assign(std::move(key_string), float_value);
      insert_ok = insert.second;
    } else if (py::isinstance<py::str>(value)) {
      std::string string_value = py_str_to_toml_string(value);
      auto insert = t.insert_or_assign(std::move(key_string), string_value);
      insert_ok = insert.second;
    } else if (py::isinstance<py::dict>(value)) {
      toml::table table_value =
          py_dict_to_toml_table(value.cast<py::dict>(), &chain);
      auto insert =
          t.insert_or_assign(std::move(key_string), std::move(table_value));
      insert_ok = insert.second;
    } else if (py::isinstance<py::list>(value)) {
      toml::array array_value =
          py_list_to_toml_array(value.cast<py::list>(), &chain);
      auto insert =
          t.insert_or_assign(std::move(key_string), std::move(array_value));
      insert_ok = insert.second;
    } else if (py::isinstance(value, datetime_class)) {
      // Order matters here.
      // isinstance(datetime_obj, datetime) --> true
      // isinstance(datetime_obj, date) --> true as well
      // so we need to test datetime first then date.
      toml::date_time date_time_value = value.cast<toml::date_time>();
      auto insert = t.insert_or_assign(std::move(key_string), date_time_value);
      insert_ok = insert.second;
    } else if (py::isinstance(value, date_class)) {
      toml::date date_value = value.cast<toml::date>();
      auto insert = t.insert_or_assign(std::move(key_string), date_value);
      insert_ok = insert.second;
    } else if (py::isinstance(value, time_class)) {
      toml::time time_value = value.cast<toml::time>();
      auto insert = t.insert_or_assign(std::move(key_string), time_value);
      insert_ok = insert.second;
    } else {
      std::stringstream ss;
      ss << "cannot convert value " << value << " to proper toml type"
         << std::endl;
      throw py::type_error(ss.str());
    }
    if (!insert_ok) {
      std::stringstream ss;
      ss << "cannot insert key value pair:" << key << "," << value << std::endl;
      throw py::type_error(ss.str());
    }
  }
  return t;
}
} // namespace pytomlpp
