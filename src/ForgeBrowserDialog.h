#pragma once

#include <QDialog>

QT_BEGIN_NAMESPACE
class QTabWidget;
QT_END_NAMESPACE

class ForgeBrowserDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ForgeBrowserDialog(QWidget *parent = nullptr);

private:
    QTabWidget *m_tabs = nullptr;
};
