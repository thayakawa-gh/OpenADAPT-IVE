#ifndef ADAPT_IVE_TESTS_WORKFLOWFILE_H
#define ADAPT_IVE_TESTS_WORKFLOWFILE_H
#include <IVE/Workflow/Editor/WorkflowEditor.h>
#include <QApplication>
#include <QFileDialog>
#include <QPushButton>
#include <QTimer>
#include <stdexcept>
namespace adapt::ive::test
{
// 専用の試験ボタンを本体へ設けず、利用者と同じファイル読込操作を通す。
inline void OpenWorkflowFile(WorkflowEditor& editor, const QString& path)
{
	const bool native_disabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
	bool selected = false;
	QTimer::singleShot(0, &editor, [&]
		{
			auto dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
			if (!dialog)
				return;
			dialog->selectFile(path);
			selected = QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
		});
	for (auto button : editor.findChildren<QPushButton*>())
		if (button->text() == "Open YAML…")
		{
			button->click();
			break;
		}
	QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_disabled);
	if (!selected)
		throw std::runtime_error("Workflow file dialog did not accept the fixture.");
}
} // namespace adapt::ive::test
#endif