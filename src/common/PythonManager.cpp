// clang-format off
#include "PythonAPI.h"
#include "PythonManager.h"
// clang-format on

#include "Cutter.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>

#include <cassert>

#ifdef CUTTER_ENABLE_PYTHON_BINDINGS
#    include <pyside.h>
#    include <shiboken.h>
#    ifdef HAVE_PYSIDECLEANUP
// This header is introduced in PySide 6
#        include <pysidecleanup.h>
#    endif
#    include <signalmanager.h>
#endif

#include "QtResImporter.h"

static PythonManager *uniqueInstance = nullptr;

PythonManager *PythonManager::getInstance()
{
    if (!uniqueInstance) {
        uniqueInstance = new PythonManager();
    }
    return uniqueInstance;
}

PythonManager::PythonManager() {}

PythonManager::~PythonManager() {}

void PythonManager::initPythonHome()
{
#if defined(APPIMAGE) || defined(MACOS_PYTHON_FRAMEWORK_BUNDLED)
    if (customPythonHome.isNull()) {
        auto pythonHomeDir = QDir(QCoreApplication::applicationDirPath());
#    ifdef APPIMAGE
        // Executable is in appdir/bin
        pythonHomeDir.cdUp();
        qInfo() << "Setting PYTHONHOME =" << pythonHomeDir.absolutePath() << " for AppImage.";
#    else // MACOS_PYTHON_FRAMEWORK_BUNDLED
        // @executable_path/../Frameworks/Python.framework/Versions/Current
        pythonHomeDir.cd("../Frameworks/Python.framework/Versions/Current");
        qInfo() << "Setting PYTHONHOME =" << pythonHomeDir.absolutePath()
                << " for macOS Application Bundle.";
#    endif
        customPythonHome = pythonHomeDir.absolutePath();
    }
#endif

    if (!customPythonHome.isNull()) {
        qInfo() << "PYTHONHOME =" << customPythonHome;
        pythonHome = Py_DecodeLocale(customPythonHome.toLocal8Bit().constData(), nullptr);
        // Py_SetPythonHome() was removed in Python 3.16; PYTHONHOME is
        // picked up from the environment.
#if PY_VERSION_HEX < 0x03100000
        Py_SetPythonHome(pythonHome);
#endif
    }
}

#ifdef CUTTER_ENABLE_PYTHON_BINDINGS
#    if PY_VERSION_HEX >= 0x030F0000
extern "C" PySlot *PyModExport_CutterBindings(void);

// PythonAPI.h limits declarations to the Python 3.5 stable ABI.
extern "C" {
PyAPI_FUNC(PyObject *) PyModule_FromSlotsAndSpec(const PySlot *slots, PyObject *spec);
PyAPI_FUNC(int) PyModule_Exec(PyObject *module);
}

static bool initializeCutterBindings()
{
    PyObject *machinery = PyImport_ImportModule("importlib.machinery");
    if (!machinery) {
        return false;
    }

    PyObject *moduleSpecType = PyObject_GetAttrString(machinery, "ModuleSpec");
    PyObject *builtinImporter = PyObject_GetAttrString(machinery, "BuiltinImporter");
    Py_DECREF(machinery);
    if (!moduleSpecType || !builtinImporter) {
        Py_XDECREF(moduleSpecType);
        Py_XDECREF(builtinImporter);
        return false;
    }

    PyObject *moduleName = PyUnicode_FromString("CutterBindings");
    if (!moduleName) {
        Py_DECREF(moduleSpecType);
        Py_DECREF(builtinImporter);
        return false;
    }

    PyObject *spec =
            PyObject_CallFunctionObjArgs(moduleSpecType, moduleName, builtinImporter, nullptr);
    Py_DECREF(moduleName);
    Py_DECREF(moduleSpecType);
    Py_DECREF(builtinImporter);
    if (!spec) {
        return false;
    }

    PyObject *module = PyModule_FromSlotsAndSpec(PyModExport_CutterBindings(), spec);
    Py_DECREF(spec);
    if (!module) {
        return false;
    }

    PyObject *modules = PyImport_GetModuleDict();
    if (PyDict_SetItemString(modules, "CutterBindings", module) < 0) {
        Py_DECREF(module);
        return false;
    }

    if (PyModule_Exec(module) < 0) {
        PyDict_DelItemString(modules, "CutterBindings");
        Py_DECREF(module);
        return false;
    }

    Py_DECREF(module);
    return true;
}
#    else
extern "C" PyObject *PyInit_CutterBindings();
#    endif
#endif

void PythonManager::initialize()
{
    initPythonHome();

    PyImport_AppendInittab("_cutter", &PyInit_api);
    PyImport_AppendInittab("_qtres", &PyInit_qtres);
#ifdef CUTTER_ENABLE_PYTHON_BINDINGS
#    if PY_VERSION_HEX < 0x030F0000
    PyImport_AppendInittab("CutterBindings", &PyInit_CutterBindings);
#    endif
#endif
    Py_Initialize();
#ifdef CUTTER_ENABLE_PYTHON_BINDINGS
#    if PY_VERSION_HEX >= 0x030F0000
    if (!initializeCutterBindings()) {
        qCritical() << "Failed to initialize the CutterBindings Python module:";
        PyErr_Print();
    }
#    endif
#endif
    // PyEval_InitThreads() is a no-op starting from Python 3.9 and was
    // removed in Python 3.13.
#if PY_VERSION_HEX < 0x03090000
    PyEval_InitThreads();
#endif
    pyThreadStateCounter = 1; // we have the thread now => 1

    RegQtResImporter();

    saveThread();
}

#ifdef CUTTER_ENABLE_PYTHON_BINDINGS
static void pySideDestructionVisitor(SbkObject *pyObj, void *data)
{
    void **realData = reinterpret_cast<void **>(data);
    auto pyQApp = reinterpret_cast<SbkObject *>(realData[0]);
    auto pyQObjectType = reinterpret_cast<PyTypeObject *>(realData[1]);

    if (pyObj == pyQApp || !PyObject_TypeCheck(pyObj, pyQObjectType)) {
        return;
    }
    if (!Shiboken::Object::hasOwnership(pyObj) || !Shiboken::Object::isValid(pyObj, false)) {
        return;
    }

    const char *reprStr = "";
    PyObject *repr = PyObject_Repr(reinterpret_cast<PyObject *>(pyObj));
    PyObject *reprBytes;
    if (repr) {
        reprBytes = PyUnicode_AsUTF8String(repr);
        reprStr = PyBytes_AsString(reprBytes);
    }
    qWarning() << "Warning: QObject from Python remaining (leaked from plugin?):" << reprStr;
    if (repr) {
        Py_DecRef(reprBytes);
        Py_DecRef(repr);
    }

    Shiboken::Object::setValidCpp(pyObj, false);
    Py_BEGIN_ALLOW_THREADS Shiboken::callCppDestructor<QObject>(
            Shiboken::Object::cppPointer(pyObj, pyQObjectType));
    Py_END_ALLOW_THREADS
};
#endif

void PythonManager::shutdown()
{
    emit willShutDown();

    restoreThread();

#ifdef CUTTER_ENABLE_PYTHON_BINDINGS
    // This is necessary to prevent a segfault when the RizinWrapper instance is deleted after the
    // Shiboken::BindingManager
    Core()->setProperty("_PySideInvalidatePtr", QVariant());

    // see PySide::destroyQCoreApplication()
#    if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    PySide::SignalManager::instance().clear();
#    endif
    Shiboken::BindingManager &bm = Shiboken::BindingManager::instance();
    SbkObject *pyQApp = bm.retrieveWrapper(QCoreApplication::instance());
    PyTypeObject *pyQObjectType = Shiboken::Conversions::getPythonTypeObject("QObject*");
    void *data[2] = { pyQApp, pyQObjectType };
    bm.visitAllPyObjects(&pySideDestructionVisitor, &data);

    PySide::runCleanupFunctions();
#endif

    if (pythonHome) {
        PyMem_Free(pythonHome);
    }

    Py_Finalize();
}

void PythonManager::addPythonPath(char *path)
{
    restoreThread();

    PyObject *sysModule = PyImport_ImportModule("sys");
    if (!sysModule) {
        return;
    }
    PyObject *pythonPath = PyObject_GetAttrString(sysModule, "path");
    if (!pythonPath) {
        return;
    }
    PyObject *append = PyObject_GetAttrString(pythonPath, "append");
    if (!append) {
        return;
    }
    PyObject_CallFunction(append, "(s)", path);

    saveThread();
}

void PythonManager::restoreThread()
{
    pyThreadStateCounter++;
    if (pyThreadStateCounter == 1 && pyThreadState) {
        PyEval_RestoreThread(pyThreadState);
    }
}

void PythonManager::saveThread()
{
    pyThreadStateCounter--;
    assert(pyThreadStateCounter >= 0);
    if (pyThreadStateCounter == 0) {
        pyThreadState = PyEval_SaveThread();
    }
}
