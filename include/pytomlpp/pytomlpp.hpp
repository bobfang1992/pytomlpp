#pragma once

// pytomlpp config
#ifndef PYTOMLPP_USE_TL_OPTIONAL
#ifdef __APPLE__
#define PYTOMLPP_USE_TL_OPTIONAL 1
#else
#define PYTOMLPP_USE_TL_OPTIONAL 0
#endif
#endif // PYTOMLPP_USE_TL_OPTIONAL
#ifndef PYTOMLPP_PROFILING
#define PYTOMLPP_PROFILING 0 // see a profiling summary on shutdown
#endif

// toml++ config
#define TOML_ENABLE_WINDOWS_COMPAT 0
#define TOML_HEADER_ONLY 0
// Stay on TOML 1.0, which is what the standard library's tomllib reads
#define TOML_LANG_MAJOR 1
#define TOML_LANG_MINOR 0
#define TOML_LANG_PATCH 0
// Same depth for arrays as toml++ 3.4. Going much higher overflows the 128 KiB
// stack that threads get on musl (Alpine), so malicious input could crash us.
#define TOML_MAX_NESTED_VALUES 256
#ifdef __APPLE__
#define TOML_INT_CHARCONV 0
#endif
#if PYTOMLPP_USE_TL_OPTIONAL
#define TOML_OPTIONAL_TYPE tl::optional
#endif
// Workaround for MSVC "legacy lambda processor" bug causing error C2057
// Disables conditional noexcept in lambdas which MSVC's legacy lambda processor
// cannot handle See: https://github.com/marzer/tomlplusplus/issues
#ifdef _MSC_VER
#define TOML_DISABLE_CONDITIONAL_NOEXCEPT_LAMBDA 1
#endif

// common includes
#include <string>
#include <sstream>
#include <exception>
#include <pybind11/pybind11.h>
#if PYTOMLPP_USE_TL_OPTIONAL
#include <optional.hpp>
#endif
#include "compilers.hpp"
PYTOMLPP_PUSH_OPTIMIZATIONS;
#include <tomlplusplus/include/toml++/toml.h>
PYTOMLPP_POP_OPTIMIZATIONS;

// namespace and type forward declarations
namespace py = pybind11;
namespace pytomlpp {
using namespace pybind11::literals;

[[nodiscard]] py::list toml_array_to_py_list(toml::array &&);
[[nodiscard]] py::dict toml_table_to_py_dict(toml::table &&);

// The chain of containers currently being converted, innermost first.
// Used to detect circular references, which would otherwise recurse forever.
struct container_chain {
  py::handle container;
  const container_chain *parent;
};

[[nodiscard]] toml::table
py_dict_to_toml_table(const py::dict &, const container_chain * = nullptr);
[[nodiscard]] toml::array
py_list_to_toml_array(const py::list &, const container_chain * = nullptr);

struct DecodeError : public std::exception {
  std::string err_message;
  int start_line;
  int start_col;
  int end_line;
  int end_col;
  std::shared_ptr<const std::string> path;

  DecodeError(const std::string &message) noexcept : err_message(message) {}

  DecodeError(const std::string &message, int start_line, int start_col,
              int end_line, int end_col,
              const std::shared_ptr<const std::string> &path) noexcept
      : err_message(message), start_line(start_line), start_col(start_col),
        end_line(end_line), end_col(end_col), path(path) {}

  const char *what() const noexcept override { return err_message.c_str(); }
};
} // namespace pytomlpp

namespace pybind11::detail {
template <> class type_caster<toml::date> {
public:
  using type = toml::date;
  bool load(handle, bool);
  static handle cast(const type &, return_value_policy /* policy */,
                     handle /* parent */);
  PYBIND11_TYPE_CASTER(type, _("datetime.date"));
};

template <> class type_caster<toml::time> {
public:
  using type = toml::time;
  bool load(handle, bool);
  static handle cast(const type &, return_value_policy /* policy */,
                     handle /* parent */);
  PYBIND11_TYPE_CASTER(type, _("datetime.time"));
};

template <> class type_caster<toml::date_time> {
public:
  using type = toml::date_time;
  bool load(handle, bool);
  static handle cast(const type &src, return_value_policy /* policy */,
                     handle /* parent */);
  PYBIND11_TYPE_CASTER(type, _("datetime.datetime"));
};
} // namespace pybind11::detail
