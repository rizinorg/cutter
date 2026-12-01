#include "TempConfig.h"

#include "core/Cutter.h"

#include <cassert>

TempConfig::TempConfig() : TempConfig(Session()) {}

TempConfig::TempConfig(CoreSession *session) : session(session) {}

TempConfig::~TempConfig()
{
    auto rizin = session->lock();
    for (auto i = resetValues.constBegin(); i != resetValues.constEnd(); ++i) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        switch (i.value().typeId()) {
        case QMetaType::Type::QString:
            rizin->setConfig(i.key(), i.value().toString());
            break;
        case QMetaType::Type::Int:
            rizin->setConfig(i.key(), i.value().toInt());
            break;
        case QMetaType::Type::Bool:
            rizin->setConfig(i.key(), i.value().toBool());
            break;
        default:
            assert(false);
            break;
        }
#else
        switch (i.value().type()) {
        case QVariant::String:
            rizin->setConfig(i.key(), i.value().toString());
            break;
        case QVariant::Int:
            rizin->setConfig(i.key(), i.value().toInt());
            break;
        case QVariant::Bool:
            rizin->setConfig(i.key(), i.value().toBool());
            break;
        default:
            assert(false);
            break;
        }
#endif
    }
}

TempConfig &TempConfig::set(const QString &key, const QString &value)
{
    auto rizin = session->lock();
    if (!resetValues.contains(key)) {
        resetValues[key] = rizin->getConfig(key);
    }

    rizin->setConfig(key, value);
    return *this;
}

TempConfig &TempConfig::set(const QString &key, const char *value)
{
    auto rizin = session->lock();
    if (!resetValues.contains(key)) {
        resetValues[key] = rizin->getConfig(key);
    }

    rizin->setConfig(key, value);
    return *this;
}

TempConfig &TempConfig::set(const QString &key, int value)
{
    auto rizin = session->lock();
    if (!resetValues.contains(key)) {
        resetValues[key] = rizin->getConfigi(key);
    }

    rizin->setConfig(key, value);
    return *this;
}

TempConfig &TempConfig::set(const QString &key, bool value)
{
    auto rizin = session->lock();
    if (!resetValues.contains(key)) {
        resetValues[key] = rizin->getConfigb(key);
    }

    rizin->setConfig(key, value);
    return *this;
}
