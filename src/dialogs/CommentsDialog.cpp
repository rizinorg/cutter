#include "CommentsDialog.h"

#include "core/sessions/Session.h"
#include "ui_CommentsDialog.h"

#include <QErrorMessage>

CommentsDialog::CommentsDialog(QWidget *parent) : QDialog(parent), ui(new Ui::CommentsDialog)
{
    ui->setupUi(this);
    setWindowFlags(windowFlags() & (~Qt::WindowContextHelpButtonHint));

    // Event filter for capturing Ctrl/Cmd+Return
    ui->textEdit->installEventFilter(this);

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &CommentsDialog::onButtonBoxAccepted);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &CommentsDialog::onButtonBoxRejected);
}

CommentsDialog::~CommentsDialog() {}

void CommentsDialog::onButtonBoxAccepted() {}

void CommentsDialog::onButtonBoxRejected()
{
    close();
}

QString CommentsDialog::getComment()
{
    QString ret = ui->textEdit->document()->toPlainText();
    return ret;
}

void CommentsDialog::setComment(const QString &comment)
{
    ui->textEdit->document()->setPlainText(comment);
}

void CommentsDialog::addOrEditComment(Session *session, RVA offset, QWidget *parent)
{
    const QString comment = LOCK(session, { return rizin->getCommentAt(offset); });
    CommentsDialog dialog(parent);

    if (comment.isNull() || comment.isEmpty()) {
        dialog.setWindowTitle(tr("Add Comment at %1").arg(rzAddressString(offset)));
    } else {
        dialog.setWindowTitle(tr("Edit Comment at %1").arg(rzAddressString(offset)));
    }

    dialog.setComment(comment);
    if (!dialog.exec()) {
        return;
    }

    const QString newComment = dialog.getComment();
    if (newComment == comment) {
        return;
    }

    if (newComment.isEmpty()) {
        LOCK(session, { rizin->delComment(offset); });
    } else {
        LOCK(session, { rizin->setComment(offset, newComment); });
    }
}

bool CommentsDialog::eventFilter(QObject * /*obj*/, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);

        // Confirm comment by pressing Ctrl/Cmd+Return
        if ((keyEvent->modifiers() & Qt::ControlModifier)
            && ((keyEvent->key() == Qt::Key_Enter) || (keyEvent->key() == Qt::Key_Return))) {
            this->accept();
            return true;
        }
    }

    return false;
}
