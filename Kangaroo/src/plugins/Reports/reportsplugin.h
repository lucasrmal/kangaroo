#pragma once

#include <KangarooLib/iplugin.h>

#include <QObject>

class ReportsPlugin : public QObject, public KLib::IPlugin {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID "Kangaroo.IPlugin/1.0")
  Q_INTERFACES(KLib::IPlugin)

 public:
  bool initialize(QString& error) override;
  QString name() const override { return "Reports"; }
  QString version() const override { return "1.0"; }
  QString description() const override {
    return tr("Spending and income reports by category.");
  }
  QString author() const override;
  QString copyright() const override;
  QString url() const override;
  QStringList requiredPlugins() const override { return {"TabInterface"}; }
};
