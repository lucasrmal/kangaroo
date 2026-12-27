#pragma once

#include <KangarooLib/ui/dialogs/camsegdialog.h>

namespace KLib {
class Payee;
}

class FormPayeeTransactions : public KLib::CAMSEGDialog {
  Q_OBJECT

 public:
  explicit FormPayeeTransactions(const KLib::Payee* payee, QWidget* parent);

  int accountId() const { return m_accountId; }
  int transactionId() const { return m_transactionId; }

 private:
  void choose(int accountId, int transactionId);

  int m_accountId = -1;
  int m_transactionId = -1;
};
