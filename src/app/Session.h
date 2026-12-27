// The picker side of a portal call: one PickRequest in, a response code and a PickResult out
#pragma once

#include "PickRequest.h"

#include <QObject>

namespace erabu {

enum class Response : uint { Success = 0, Cancelled = 1, Other = 2 };

class PickerHost : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    // false when the picker UI failed to load; calls then go to KDE
    virtual bool available() const = 0;
    virtual bool busy() const = 0;
    virtual void begin(quint64 id, const PickRequest &request) = 0;
    virtual void cancel(quint64 id) = 0;

signals:
    void finished(quint64 id, erabu::Response response, const erabu::PickResult &result);
};

} // namespace erabu
