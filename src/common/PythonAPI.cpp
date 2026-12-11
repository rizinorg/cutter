#include "PythonAPI.h"

#include "CutterApplication.h"
#include "CutterConfig.h"
#include "core/sessions/Session.h"

#include <QFile>

/**
 * @brief Python API works with this session. It's the main window's session for now
 */
static Session *pythonSession()
{
    // TODO: update this when multiple sessions are involved
    // (PremadeS)
    MainWindow *main = static_cast<CutterApplication *>(qApp)->getMainWindow();
    return main ? main->getSession() : nullptr;
}

PyObject *api_version(PyObject *self, PyObject *null)
{
    Q_UNUSED(self)
    Q_UNUSED(null)
    return PyUnicode_FromString(CUTTER_VERSION_FULL);
}

/**
 * @brief Runs a command for cutter.cmd() and cutter.cmdRaw()
 * @param raw Run the command without parsing special characters
 */
static PyObject *runCommand(PyObject *args, bool raw)
{
    char *command;
    if (!PyArg_ParseTuple(args, "s:command", &command)) {
        return nullptr;
    }
    Session *session = pythonSession();
    if (!session) {
        return PyUnicode_FromString("");
    }
    const QString result =
            LOCK(session, { return raw ? rizin->cmdRaw(command) : rizin->cmd(command); });
    return PyUnicode_FromString(result.toUtf8().constData());
}

PyObject *api_cmd(PyObject *self, PyObject *args)
{
    Q_UNUSED(self);
    return runCommand(args, false);
}

PyObject *api_cmdRaw(PyObject *self, PyObject *args)
{
    Q_UNUSED(self);
    return runCommand(args, true);
}

PyObject *api_refresh(PyObject *self, PyObject *args)
{
    Q_UNUSED(self);
    Q_UNUSED(args);
    if (Session *session = pythonSession()) {
        session->triggerRefreshAll();
    }
    Py_RETURN_NONE;
}

PyObject *api_message(PyObject *self, PyObject *args, PyObject *kwargs)
{
    Q_UNUSED(self);
    char *message;
    int debug = 0;
    static const char *kwlist[] = { "", "debug", NULL };
    if (!PyArg_ParseTupleAndKeywords(args, kwargs, "s|i", const_cast<char **>(kwlist), &message,
                                     &debug)) {
        return NULL;
    }
    if (Session *session = pythonSession()) {
        session->message(QString(message), debug);
    }
    Py_RETURN_NONE;
}

PyMethodDef CutterMethods[] = {
    { "version", api_version, METH_NOARGS, "Returns Cutter current version" },
    { "cmd", api_cmd, METH_VARARGS, "Execute a command inside Cutter" },
    { "cmdRaw", api_cmdRaw, METH_VARARGS,
      "Execute a command inside Cutter without parsing special characters" },
    { "refresh", api_refresh, METH_NOARGS, "Refresh Cutter widgets" },
    { "message", (PyCFunction)(void *)/* don't remove this double cast! */ api_message,
      METH_VARARGS | METH_KEYWORDS, "Print message" },
    { NULL, NULL, 0, NULL }
};

PyModuleDef CutterModule = {
    PyModuleDef_HEAD_INIT, "_cutter", NULL, -1, CutterMethods, NULL, NULL, NULL, NULL
};

PyObject *PyInit_api()
{
    return PyModule_Create(&CutterModule);
}
