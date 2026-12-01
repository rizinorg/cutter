#ifndef CUTTER_H
#define CUTTER_H

#include "sessions/Session.h"

#define Core() (LegacyLock { Session::instance() })
#define Signal() Session::instance()->getWrapper()
#define Session() Session::instance()

#endif // CUTTER_H