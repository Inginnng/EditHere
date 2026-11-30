# QtKeychain 0.15.0 adds the MSVC-only /utf-8 flag to every Windows compiler.
# Patch the pinned source before its subdirectory is configured, including for
# standalone AI-module exports. Preserve the original flag for MSVC.
set(path "${SOURCE_DIR}/qtkeychain/CMakeLists.txt")
file(READ "${path}" source)
set(original "    add_definitions( /utf-8 -DUNICODE )")
set(patched "    if(MSVC)\n        add_compile_options(/utf-8)\n    endif()\n    add_compile_definitions(UNICODE)")
if(source MATCHES "add_definitions\\( /utf-8 -DUNICODE \\)")
  string(REPLACE "${original}" "${patched}" source "${source}")
  file(WRITE "${path}" "${source}")
elseif(NOT source MATCHES "add_compile_definitions\\(UNICODE\\)")
  message(FATAL_ERROR "QtKeychain compiler-flag patch no longer matches the pinned source.")
endif()

# A libsecret lookup can finish after the job has been destroyed (Linux CI
# startup-flow SIGSEGV): track JobPrivate with QPointer and bail out of the
# callback when it is already gone.
set(path "${SOURCE_DIR}/qtkeychain/libsecret.cpp")
file(READ "${path}" source)
set(lookup_guard "if (arg && arg->self)")
string(REPLACE "#include <QLibrary>\n\n" "#include <QLibrary>\n#include <QPointer>\n\n" patched "${source}")
string(REPLACE "    QKeychain::JobPrivate *self;\n    QString user;"
  "    QPointer<QKeychain::JobPrivate> self;\n    QString user;" patched "${patched}")
string(REPLACE "    if (arg) {\n        if (error) {"
  "    ${lookup_guard} {\n        if (error) {" patched "${patched}")
string(FIND "${patched}" "${lookup_guard}" guard_index)
if(NOT patched MATCHES "#include <QPointer>" OR
    NOT patched MATCHES "QPointer<QKeychain::JobPrivate> self;" OR guard_index EQUAL -1)
  message(FATAL_ERROR "QtKeychain libsecret lookup patch no longer matches the pinned source.")
endif()
if(NOT patched STREQUAL source)
  file(WRITE "${path}" "${patched}")
endif()
