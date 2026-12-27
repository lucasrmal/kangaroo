#pragma once

#include <KangarooLib/ui/dialogs/camsegdialog.h>

namespace KLib {
class LedgerController;
}

class FormExportTransactions : public KLib::CAMSEGDialog {
  Q_OBJECT

 public:
  FormExportTransactions(const KLib::LedgerController* ledger,
                         const QList<int>& rows, QWidget* parent);

 private:
  QString m_text;
  QString m_html;
};
