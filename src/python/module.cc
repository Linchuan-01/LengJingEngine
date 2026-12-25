#include "src/python/py_compat.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

extern "C" __declspec(dllexport) PyObject* PyInit_LengJingEngine();

#include "src/core/context.h"
#include "src/core/json.h"
#include "src/core/profile.h"
#include "src/core/runtime.h"

namespace {

PyObject* g_js_error = nullptr;

typedef struct {
  PyObject_HEAD
  Profile* profile;
} PyFingerprint;

typedef struct {
  PyObject_HEAD
  Runtime* runtime;
} PyRuntime;

typedef struct {
  PyObject_HEAD
  Context* context;
  PyRuntime* runtime;
} PyContext;

PyTypeObject FingerprintType = {PyVarObject_HEAD_INIT(nullptr, 0)};
PyTypeObject RuntimeType = {PyVarObject_HEAD_INIT(nullptr, 0)};
PyTypeObject ContextType = {PyVarObject_HEAD_INIT(nullptr, 0)};

// ---------------------------------------------------------------------------
// Fingerprint
// ---------------------------------------------------------------------------

int PyFingerprint_init(PyFingerprint* self, PyObject* args, PyObject* kwds) {
  static const char* kwlist[] = {"overrides", nullptr};
  PyObject* overrides = nullptr;
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "|O", (char**)kwlist,
                                   &overrides)) {
    return -1;
  }
  delete self->profile;
  self->profile = new Profile(Profile::Defaults());
  if (overrides && overrides != Py_None) {
    Json json;
    std::string err;
    if (!Json::FromPy(overrides, &json, &err)) {
      PyErr_SetString(PyExc_TypeError, err.c_str());
      delete self->profile;
      self->profile = nullptr;
      return -1;
    }
    self->profile->Merge(json);
  }
  return 0;
}

void PyFingerprint_dealloc(PyFingerprint* self) {
  delete self->profile;
  self->profile = nullptr;
  Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyObject* PyFingerprint_merge(PyFingerprint* self, PyObject* args) {
  PyObject* overrides = nullptr;
  if (!PyArg_ParseTuple(args, "O", &overrides)) return nullptr;
  if (!self->profile) {
    PyErr_SetString(PyExc_RuntimeError, "fingerprint is not initialized");
    return nullptr;
  }
  Json json;
  std::string err;
  if (!Json::FromPy(overrides, &json, &err)) {
    PyErr_SetString(PyExc_TypeError, err.c_str());
    return nullptr;
  }
  PyFingerprint* out = PyObject_New(PyFingerprint, &FingerprintType);
  if (!out) return nullptr;
  out->profile = new Profile(*self->profile);
  out->profile->Merge(json);
  return reinterpret_cast<PyObject*>(out);
}

PyObject* PyFingerprint_to_dict(PyFingerprint* self, PyObject*) {
  if (!self->profile) Py_RETURN_NONE;
  return self->profile->root.ToPy();
}

PyObject* PyFingerprint_validate(PyFingerprint* self, PyObject*) {
  if (!self->profile) Py_RETURN_NONE;
  std::vector<std::string> diagnostics = self->profile->Validate();
  PyObject* list = PyList_New(static_cast<Py_ssize_t>(diagnostics.size()));
  if (!list) return nullptr;
  for (size_t i = 0; i < diagnostics.size(); ++i) {
    PyObject* item = PyUnicode_DecodeUTF8(
        diagnostics[i].data(), static_cast<Py_ssize_t>(diagnostics[i].size()),
        "replace");
    if (!item) {
      Py_DECREF(list);
      return nullptr;
    }
    if (PyList_SetItem(list, static_cast<Py_ssize_t>(i), item) != 0) {
      Py_DECREF(list);
      return nullptr;
    }
  }
  return list;
}

PyObject* PyFingerprint_chrome156_win64(PyObject*, PyObject*) {
  PyFingerprint* out = PyObject_New(PyFingerprint, &FingerprintType);
  if (!out) return nullptr;
  out->profile = new Profile(Profile::Defaults());
  return reinterpret_cast<PyObject*>(out);
}

PyMethodDef Fingerprint_methods[] = {
    {"merge", (PyCFunction)PyFingerprint_merge, METH_VARARGS,
     "Return a new fingerprint with a deep-merged override dict."},
    {"to_dict", (PyCFunction)PyFingerprint_to_dict, METH_NOARGS,
     "Return the fingerprint as a Python dict."},
    {"validate", (PyCFunction)PyFingerprint_validate, METH_NOARGS,
     "Return a list of consistency diagnostics."},
    {"chrome156_win64", (PyCFunction)PyFingerprint_chrome156_win64,
     METH_NOARGS | METH_CLASS, "Create the built-in Chrome 156 Windows x64 "
                               "fingerprint."},
    {nullptr, nullptr, 0, nullptr}};

// ---------------------------------------------------------------------------
// Runtime
// ---------------------------------------------------------------------------

int PyRuntime_init(PyRuntime* self, PyObject* args, PyObject* kwds) {
  static const char* kwlist[] = {"fingerprint", "config", "tool_namespace",
                                 "time_mode", nullptr};
  PyObject* fingerprint = nullptr;
  PyObject* config = nullptr;
  const char* tool_namespace = "__lengjing__";
  const char* time_mode = "";
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "|OOsz", (char**)kwlist,
                                   &fingerprint, &config, &tool_namespace,
                                   &time_mode)) {
    return -1;
  }
  bool logical_time = true;
  bool real_network = false;
  std::string proxy;
  if (time_mode && *time_mode) {
    logical_time = std::string(time_mode) != "system";
  }

  std::shared_ptr<Profile> profile =
      std::make_shared<Profile>(Profile::Defaults());
  if (fingerprint && fingerprint != Py_None) {
    if (PyObject_TypeCheck(fingerprint, &FingerprintType)) {
      PyFingerprint* fp = reinterpret_cast<PyFingerprint*>(fingerprint);
      if (fp->profile) profile = std::make_shared<Profile>(*fp->profile);
    } else if (PyDict_Check(fingerprint)) {
      Json overrides;
      std::string err;
      if (!Json::FromPy(fingerprint, &overrides, &err)) {
        PyErr_SetString(PyExc_TypeError, err.c_str());
        return -1;
      }
      profile->Merge(overrides);
    } else {
      PyErr_SetString(PyExc_TypeError,
                      "fingerprint must be a dict or LengJingEngine.Fingerprint");
      return -1;
    }
  }
  profile->Derive();

  if (config && config != Py_None) {
    Json cfg;
    std::string err;
    if (!Json::FromPy(config, &cfg, &err)) {
      PyErr_SetString(PyExc_TypeError, err.c_str());
      return -1;
    }
    const Json* timezone = cfg.Find("timezone");
    if (timezone && timezone->IsString()) {
      profile->root.Set("timezone", *timezone);
    }
    const Json* locale = cfg.Find("locale");
    if (locale && locale->IsString()) {
      profile->root.Set("locale", *locale);
    }
    const Json* mode = cfg.Find("time.mode");
    if (!mode) mode = cfg.Find("time_mode");
    if (mode && mode->IsString()) {
      logical_time = mode->AsString() != "system";
    }
    const Json* real = cfg.Find("real_network");
    if (real && real->IsBool()) real_network = real->AsBool();
    const Json* proxy_value = cfg.Find("proxy");
    if (proxy_value && proxy_value->IsString()) {
      proxy = proxy_value->AsString();
    }
  }

  delete self->runtime;
  self->runtime = new Runtime(profile,
                              tool_namespace ? tool_namespace : "__lengjing__",
                              logical_time, real_network, proxy);
  return 0;
}

void PyRuntime_dealloc(PyRuntime* self) {
  delete self->runtime;
  self->runtime = nullptr;
  Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyObject* PyRuntime_new_context(PyRuntime* self, PyObject* args,
                                PyObject* kwds) {
  static const char* kwlist[] = {"url", nullptr};
  const char* url = "";
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "|z", (char**)kwlist, &url)) {
    return nullptr;
  }
  if (!self->runtime || self->runtime->closed()) {
    PyErr_SetString(PyExc_RuntimeError, "runtime is closed");
    return nullptr;
  }
  Context* context = self->runtime->NewContext(url ? url : "");
  if (!context) {
    PyErr_SetString(PyExc_RuntimeError, "failed to create context");
    return nullptr;
  }
  PyContext* out = PyObject_New(PyContext, &ContextType);
  if (!out) {
    delete context;
    return nullptr;
  }
  out->context = context;
  out->runtime = self;
  Py_INCREF(self);
  return reinterpret_cast<PyObject*>(out);
}

PyObject* PyRuntime_close(PyRuntime* self, PyObject*) {
  if (self->runtime) self->runtime->Close();
  Py_RETURN_NONE;
}

PyObject* PyRuntime_enter(PyRuntime* self, PyObject*) {
  Py_INCREF(self);
  return reinterpret_cast<PyObject*>(self);
}

PyObject* PyRuntime_exit(PyRuntime* self, PyObject*) {
  if (self->runtime) self->runtime->Close();
  Py_RETURN_FALSE;
}

PyObject* PyRuntime_get_fingerprint(PyRuntime* self, void*) {
  if (!self->runtime) Py_RETURN_NONE;
  PyFingerprint* out = PyObject_New(PyFingerprint, &FingerprintType);
  if (!out) return nullptr;
  out->profile = new Profile(*self->runtime->profile());
  return reinterpret_cast<PyObject*>(out);
}

PyGetSetDef Runtime_getset[] = {
    {"fingerprint", (getter)PyRuntime_get_fingerprint, nullptr,
     "Resolved fingerprint profile.", nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};

PyMethodDef Runtime_methods[] = {
    {"new_context", (PyCFunction)PyRuntime_new_context,
     METH_VARARGS | METH_KEYWORDS, "Create a new JS context (page)."},
    {"close", (PyCFunction)PyRuntime_close, METH_NOARGS, "Close the runtime."},
    {"__enter__", (PyCFunction)PyRuntime_enter, METH_NOARGS, nullptr},
    {"__exit__", (PyCFunction)PyRuntime_exit, METH_VARARGS, nullptr},
    {nullptr, nullptr, 0, nullptr}};

// ---------------------------------------------------------------------------
// Context
// ---------------------------------------------------------------------------

void PyContext_dealloc(PyContext* self) {
  delete self->context;
  self->context = nullptr;
  Py_XDECREF(self->runtime);
  Py_TYPE(self)->tp_free(reinterpret_cast<PyObject*>(self));
}

PyObject* PyContext_eval(PyContext* self, PyObject* args, PyObject* kwds) {
  static const char* kwlist[] = {"source", "name", "to_py", nullptr};
  const char* source = nullptr;
  const char* name = "";
  int to_py = 0;
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "s|zp", (char**)kwlist, &source,
                                   &name, &to_py)) {
    return nullptr;
  }
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  if (!self->runtime || !self->runtime->runtime ||
      self->runtime->runtime->closed()) {
    PyErr_SetString(PyExc_RuntimeError, "runtime is closed");
    return nullptr;
  }
  std::string err;
  PyObject* result =
      self->context->Eval(source, name ? name : "", to_py != 0, &err);
  if (!result) {
    PyErr_SetString(g_js_error ? g_js_error : PyExc_RuntimeError,
                    err.empty() ? "JavaScript error" : err.c_str());
    return nullptr;
  }
  return result;
}

PyObject* PyContext_close(PyContext* self, PyObject*) {
  delete self->context;
  self->context = nullptr;
  Py_RETURN_NONE;
}

PyObject* PyContext_enter(PyContext* self, PyObject*) {
  Py_INCREF(self);
  return reinterpret_cast<PyObject*>(self);
}

PyObject* PyContext_exit(PyContext* self, PyObject*) {
  delete self->context;
  self->context = nullptr;
  Py_RETURN_FALSE;
}

PyObject* PyContext_advance(PyContext* self, PyObject* args) {
  double ms = 0;
  if (!PyArg_ParseTuple(args, "|d", &ms)) return nullptr;
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  self->context->Advance(ms);
  Py_RETURN_NONE;
}

PyObject* PyContext_sleep(PyContext* self, PyObject* args) {
  double ms = 0;
  if (!PyArg_ParseTuple(args, "|d", &ms)) return nullptr;
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  self->context->Sleep(ms);
  Py_RETURN_NONE;
}

PyObject* PyContext_tick(PyContext* self, PyObject* args) {
  double ms = 0;
  if (!PyArg_ParseTuple(args, "|d", &ms)) return nullptr;
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  self->context->Tick(ms);
  Py_RETURN_NONE;
}

PyObject* PyContext_drain(PyContext* self, PyObject*) {
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  self->context->Drain();
  Py_RETURN_NONE;
}

PyObject* PyContext_drain_microtasks(PyContext* self, PyObject*) {
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  self->context->DrainMicrotasks();
  Py_RETURN_NONE;
}

PyObject* PyContext_get_loop(PyContext* self, void*) {
  Py_INCREF(self);
  return reinterpret_cast<PyObject*>(self);
}

int ExposeOne(PyContext* self, PyObject* obj, const char* name) {
  std::string err;
  if (!self->context->Expose(obj, name ? name : "", &err)) {
    PyErr_SetString(PyExc_RuntimeError,
                    err.empty() ? "failed to expose object" : err.c_str());
    return -1;
  }
  return 0;
}

PyObject* PyContext_expose(PyContext* self, PyObject* args, PyObject* kwds) {
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  const Py_ssize_t nargs = PyTuple_Size(args);
  if (nargs < 0) return nullptr;
  if (nargs > 2) {
    PyErr_SetString(PyExc_TypeError,
                    "expose() takes at most 2 positional arguments");
    return nullptr;
  }

  PyObject* obj = nargs >= 1 ? PyTuple_GetItem(args, 0) : nullptr;
  const char* name = nullptr;
  if (nargs == 2) {
    PyObject* name_obj = PyTuple_GetItem(args, 1);
    if (!PyUnicode_Check(name_obj)) {
      PyErr_SetString(PyExc_TypeError, "expose() name must be a str");
      return nullptr;
    }
    name = PyUnicode_AsUTF8(name_obj);
    if (!name) return nullptr;
  }

  if (obj) {
    if (name && *name) {
      if (ExposeOne(self, obj, name) != 0) return nullptr;
    } else if (PyDict_Check(obj) && nargs == 1) {
      PyObject* key = nullptr;
      PyObject* value = nullptr;
      Py_ssize_t pos = 0;
      while (PyDict_Next(obj, &pos, &key, &value)) {
        const char* k = PyUnicode_AsUTF8(key);
        if (!k) {
          PyErr_Clear();
          PyErr_SetString(PyExc_TypeError,
                          "expose() dict keys must be str");
          return nullptr;
        }
        if (ExposeOne(self, value, k) != 0) return nullptr;
      }
    } else if (PyCallable_Check(obj)) {
      PyObject* name_obj = PyObject_GetAttrString(obj, "__name__");
      if (!name_obj || !PyUnicode_Check(name_obj)) {
        Py_XDECREF(name_obj);
        PyErr_SetString(PyExc_TypeError,
                        "expose() requires a name for this object");
        return nullptr;
      }
      const char* n = PyUnicode_AsUTF8(name_obj);
      int rc = n ? ExposeOne(self, obj, n) : -1;
      Py_DECREF(name_obj);
      if (rc != 0) return nullptr;
    } else {
      PyErr_SetString(PyExc_TypeError, "expose() requires a name");
      return nullptr;
    }
  }

  if (kwds) {
    PyObject* key = nullptr;
    PyObject* value = nullptr;
    Py_ssize_t pos = 0;
    while (PyDict_Next(kwds, &pos, &key, &value)) {
      const char* k = PyUnicode_AsUTF8(key);
      if (!k) {
        PyErr_Clear();
        PyErr_SetString(PyExc_TypeError, "expose() keywords must be str");
        return nullptr;
      }
      if (ExposeOne(self, value, k) != 0) return nullptr;
    }
  }
  Py_RETURN_NONE;
}

PyObject* PyContext_navigate(PyContext* self, PyObject* args,
                             PyObject* kwds) {
  static const char* kwlist[] = {"url", "headers", nullptr};
  const char* url = nullptr;
  PyObject* headers = nullptr;
  if (!PyArg_ParseTupleAndKeywords(args, kwds, "s|O", (char**)kwlist, &url,
                                   &headers)) {
    return nullptr;
  }
  if (!self->context) {
    PyErr_SetString(PyExc_RuntimeError, "context is closed");
    return nullptr;
  }
  std::vector<std::pair<std::string, std::string>> values;
  if (headers && headers != Py_None) {
    if (!PyDict_Check(headers)) {
      PyErr_SetString(PyExc_TypeError, "headers must be a dict");
      return nullptr;
    }
    PyObject* key = nullptr;
    PyObject* value = nullptr;
    Py_ssize_t pos = 0;
    while (PyDict_Next(headers, &pos, &key, &value)) {
      if (!PyUnicode_Check(key)) {
        PyErr_SetString(PyExc_TypeError, "header names must be str");
        return nullptr;
      }
      const char* name = PyUnicode_AsUTF8(key);
      if (!name) return nullptr;
      PyObject* text = PyObject_Str(value);
      if (!text) return nullptr;
      const char* data = PyUnicode_AsUTF8(text);
      if (!data) {
        Py_DECREF(text);
        return nullptr;
      }
      values.emplace_back(name, data);
      Py_DECREF(text);
    }
  }
  int status = 0;
  std::string final_url;
  std::string err;
  if (!self->context->Navigate(url, values, &status, &final_url, &err)) {
    PyErr_SetString(g_js_error ? g_js_error : PyExc_RuntimeError,
                    err.empty() ? "navigation failed" : err.c_str());
    return nullptr;
  }
  PyObject* out = PyDict_New();
  if (!out) return nullptr;
  PyObject* status_obj = PyLong_FromLong(status);
  PyObject* url_obj = PyUnicode_FromString(final_url.c_str());
  if (!status_obj || !url_obj ||
      PyDict_SetItemString(out, "status", status_obj) < 0 ||
      PyDict_SetItemString(out, "url", url_obj) < 0) {
    Py_XDECREF(status_obj);
    Py_XDECREF(url_obj);
    Py_DECREF(out);
    return nullptr;
  }
  Py_DECREF(status_obj);
  Py_DECREF(url_obj);
  return out;
}

PyGetSetDef Context_getset[] = {
    {"loop", (getter)PyContext_get_loop, nullptr,
     "Event loop facade (advance/sleep/tick/drain).", nullptr},
    {nullptr, nullptr, nullptr, nullptr, nullptr}};

PyMethodDef Context_methods[] = {
    {"eval", (PyCFunction)PyContext_eval, METH_VARARGS | METH_KEYWORDS,
     "Evaluate JavaScript and convert the result to Python."},
    {"navigate", (PyCFunction)PyContext_navigate,
     METH_VARARGS | METH_KEYWORDS,
     "Fetch a URL with //net and load the document into this context."},
    {"close", (PyCFunction)PyContext_close, METH_NOARGS, "Close the context."},
    {"advance", (PyCFunction)PyContext_advance, METH_VARARGS,
     "Advance the event loop clock by ms."},
    {"sleep", (PyCFunction)PyContext_sleep, METH_VARARGS,
     "Advance (logical) or wait (system) and run due tasks."},
    {"tick", (PyCFunction)PyContext_tick, METH_VARARGS,
     "Advance one event-loop turn."},
    {"drain", (PyCFunction)PyContext_drain, METH_NOARGS,
     "Run all currently due tasks without advancing time."},
    {"drain_microtasks", (PyCFunction)PyContext_drain_microtasks, METH_NOARGS,
     "Run pending promise/microtasks."},
    {"expose", (PyCFunction)PyContext_expose, METH_VARARGS | METH_KEYWORDS,
     "Expose Python objects under the tool data namespace."},
    {"__enter__", (PyCFunction)PyContext_enter, METH_NOARGS, nullptr},
    {"__exit__", (PyCFunction)PyContext_exit, METH_VARARGS, nullptr},
    {nullptr, nullptr, 0, nullptr}};

// ---------------------------------------------------------------------------
// Module
// ---------------------------------------------------------------------------

std::string GetDataDir() {
  const char* env = std::getenv("LENGJING_ENGINE_DATA_DIR");
  if (env && *env) return env;

  HMODULE module = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&PyInit_LengJingEngine), &module)) {
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
    if (length > 0) {
      std::wstring dir(path, length);
      const size_t slash = dir.find_last_of(L"\\/");
      if (slash != std::wstring::npos) dir = dir.substr(0, slash);
      int size = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(),
                                     static_cast<int>(dir.size()), nullptr, 0,
                                     nullptr, nullptr);
      std::string out(static_cast<size_t>(size), '\0');
      WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), static_cast<int>(dir.size()),
                          out.data(), size, nullptr, nullptr);
      return out;
    }
  }
  return ".";
}

bool InitTypes() {
  static bool initialized = false;
  if (initialized) return true;

  FingerprintType.tp_name = "LengJingEngine.Fingerprint";
  FingerprintType.tp_basicsize = sizeof(PyFingerprint);
  FingerprintType.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE;
  FingerprintType.tp_doc = "Browser fingerprint profile.";
  FingerprintType.tp_new = PyType_GenericNew;
  FingerprintType.tp_init = (initproc)PyFingerprint_init;
  FingerprintType.tp_dealloc = (destructor)PyFingerprint_dealloc;
  FingerprintType.tp_methods = Fingerprint_methods;

  RuntimeType.tp_name = "LengJingEngine.Runtime";
  RuntimeType.tp_basicsize = sizeof(PyRuntime);
  RuntimeType.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE;
  RuntimeType.tp_doc = "A V8 isolate plus a browser environment.";
  RuntimeType.tp_new = PyType_GenericNew;
  RuntimeType.tp_init = (initproc)PyRuntime_init;
  RuntimeType.tp_dealloc = (destructor)PyRuntime_dealloc;
  RuntimeType.tp_methods = Runtime_methods;
  RuntimeType.tp_getset = Runtime_getset;

  ContextType.tp_name = "LengJingEngine.Context";
  ContextType.tp_basicsize = sizeof(PyContext);
  ContextType.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE;
  ContextType.tp_doc = "A JavaScript context (page).";
  ContextType.tp_new = PyType_GenericNew;
  ContextType.tp_dealloc = (destructor)PyContext_dealloc;
  ContextType.tp_methods = Context_methods;
  ContextType.tp_getset = Context_getset;

  if (PyType_Ready(&FingerprintType) < 0) return false;
  if (PyType_Ready(&RuntimeType) < 0) return false;
  if (PyType_Ready(&ContextType) < 0) return false;
  initialized = true;
  return true;
}

PyModuleDef LengJingEngine_module = {PyModuleDef_HEAD_INIT,
                           "LengJingEngine",
                           "Native V8 browser runtime.",
                           -1,
                           nullptr,
                           nullptr,
                           nullptr,
                           nullptr,
                           nullptr};

}  // namespace

extern "C" __declspec(dllexport) PyObject* PyInit_LengJingEngine() {
  const std::string data_dir = GetDataDir();
  Runtime::GlobalInit(data_dir);

  if (!InitTypes()) return nullptr;

  PyObject* module = PyModule_Create(&LengJingEngine_module);
  if (!module) return nullptr;

  Py_INCREF(&FingerprintType);
  if (PyModule_AddObject(module, "Fingerprint",
                         reinterpret_cast<PyObject*>(&FingerprintType)) < 0) {
    Py_DECREF(&FingerprintType);
    Py_DECREF(module);
    return nullptr;
  }
  Py_INCREF(&RuntimeType);
  if (PyModule_AddObject(module, "Runtime",
                         reinterpret_cast<PyObject*>(&RuntimeType)) < 0) {
    Py_DECREF(&RuntimeType);
    Py_DECREF(module);
    return nullptr;
  }
  Py_INCREF(&ContextType);
  if (PyModule_AddObject(module, "Context",
                         reinterpret_cast<PyObject*>(&ContextType)) < 0) {
    Py_DECREF(&ContextType);
    Py_DECREF(module);
    return nullptr;
  }

  g_js_error = PyErr_NewException("LengJingEngine.JSError", PyExc_RuntimeError, nullptr);
  if (!g_js_error) {
    Py_DECREF(module);
    return nullptr;
  }
  Py_INCREF(g_js_error);
  if (PyModule_AddObject(module, "JSError", g_js_error) < 0) {
    Py_DECREF(g_js_error);
    Py_DECREF(module);
    return nullptr;
  }

  PyModule_AddStringConstant(module, "__version__", "0.1.0");
  return module;
}
