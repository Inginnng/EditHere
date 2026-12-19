#pragma once

#include "imageset.h"
#include "ui.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <utility>

namespace h2d {
// The project owns the notes. Work on a copy until the caller accepts the
// result, using a single text editor even for a thousand independent notes.
class GroupNotesDialog final : public QDialog {
  public:
    GroupNotesDialog(const QJsonArray &notes, QWidget *parent)
        : QDialog(parent), notes_(notes) {
        setWindowTitle(QCoreApplication::translate("h2d::Editor", "整组意见"));
        resize(520, 320);
        auto *layout = new QVBoxLayout(this);
        hint_ = new QLabel(QCoreApplication::translate("h2d::Editor",
            "针对整个项目的要求会单独返回给 AI，无需给每一页重复批注。"), this);
        hint_->setWordWrap(true);
        layout->addWidget(hint_);
        auto *row = new QHBoxLayout;
        selector_ = new QComboBox(this);
        selector_->setObjectName("groupNoteSelector");
        selector_->setAccessibleName(windowTitle());
        auto *add = iconButton("note-add", QCoreApplication::translate("h2d::Editor", "添加全局批注"), this);
        auto *remove = iconButton("trash", QCoreApplication::translate("h2d::Editor", "删除批注"), this);
        add->setObjectName("addGroupNote");
        remove->setObjectName("removeGroupNote");
        row->addWidget(selector_, 1);
        row->addWidget(add);
        row->addWidget(remove);
        layout->addLayout(row);
        text_ = new QPlainTextEdit(this);
        text_->setAccessibleName(QCoreApplication::translate("h2d::Editor", "批注内容"));
        text_->setPlaceholderText(QCoreApplication::translate("h2d::Editor", "写下你的想法…"));
        layout->addWidget(text_);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &GroupNotesDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(selector_, &QComboBox::currentIndexChanged, this, &GroupNotesDialog::select);
        connect(text_, &QPlainTextEdit::textChanged, this, [this] {
            const int index = selector_->currentIndex();
            auto note = notes_.at(index).toObject();
            note["text"] = text_->toPlainText();
            notes_[index] = note;
            selector_->setItemText(index, label(index, selector_->itemData(index).toInt()));
        });
        connect(add, &QPushButton::clicked, this, [this] {
            if (text_->toPlainText().trimmed().isEmpty()) { text_->setFocus(); return; }
            notes_.append(QJsonObject{});
            refresh(int(notes_.size()) - 1);
        });
        connect(remove, &QPushButton::clicked, this, [this] {
            const int index = selector_->currentIndex();
            notes_.removeAt(index);
            refresh(index);
        });
        refresh(0);
    }

    const QJsonArray &notes() const { return notes_; }

    void accept() override {
        const auto issues = collectGroupNoteIssues(notes_, true);
        if (!issues.isEmpty()) {
            const auto &first = issues.first();
            selector_->setCurrentIndex(first.groupNoteIndex - 1);
            hint_->setText(first.reason == "group_note_too_long"
                ? QCoreApplication::translate("h2d::Editor", "整组意见不能超过 10000 字符") : first.message);
            text_->setFocus();
            return;
        }
        for (auto i = notes_.size(); i-- > 0;)
            if (notes_.at(i).toObject().value("text").toString().trimmed().isEmpty()) notes_.removeAt(i);
        QDialog::accept();
    }

  private:
    QString label(int index, int number) const {
        const auto value = notes_.at(index).toObject().value("text").toString();
        return QString("#%1  %2").arg(number).arg(value.left(40).simplified());
    }

    void select(int index) {
        if (index < 0) return;
        const QSignalBlocker blocked(text_);
        text_->setPlainText(notes_.at(index).toObject().value("text").toString());
        text_->setFocus();
    }

    void refresh(int index) {
        if (notes_.isEmpty()) notes_.append(QJsonObject{});
        const QSignalBlocker blocked(selector_);
        selector_->clear();
        // Number legacy and new entries for display without dirtying an unchanged project.
        const auto numbered = editableGroupNotes(notes_);
        for (int i = 0; i < numbered.size(); ++i) {
            const int number = numbered.at(i).toObject().value("number").toInt();
            selector_->addItem(label(i, number), number);
        }
        selector_->setCurrentIndex(qBound(0, index, int(notes_.size()) - 1));
        select(selector_->currentIndex());
    }

    QJsonArray notes_;
    QComboBox *selector_;
    QPlainTextEdit *text_;
    QLabel *hint_;
};
} // namespace h2d
