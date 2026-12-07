#include "src/ui/frameless_dialog_frame.h"

#include <QtWidgets/QWidget>

namespace MeetingUI {

void installFramelessDialogFrame(QWidget &window, FramelessDialogFrameOptions options) {
	window.setProperty("framelessSquareBorder", true);
	Q_UNUSED(options);
}

void installNativeDialogDecoration(QWidget &window) {
	Q_UNUSED(window);
}

} // namespace MeetingUI
