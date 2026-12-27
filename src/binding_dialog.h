#pragma once
#include "device.h"
class QWidget;

// Returns an invalid value when the dialog is cancelled. Captures key events
// only while the dialog's input control has keyboard focus.
QVariant chooseBinding(QWidget *parent, const QList<Choice> &choices, const QVariant &current);
QString bindingLabel(const QList<Choice> &choices, const QVariant &value);
