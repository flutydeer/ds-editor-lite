#include "tst_editor_interaction.h"

#include "UI/Views/Common/EditorTouchpadFrame.h"

#include <QTest>

namespace {
    using EditorTouchpadFrame::Contact;

    Contact contact(double x, bool down = true) {
        Contact value;
        value.position = QPointF(x, 0.0);
        value.down = down;
        return value;
    }
} // namespace

// Windows keeps the record of a contact that lifted in the report that ends it,
// with POINTER_FLAG_UP set, so a gesture whose fingers leave together still
// arrives as two records. The contacts that are still down decide whether the
// frame holds a two-finger gesture, and only those are the gesture's pair.
void EditorInteractionTests::touchpadTheLivePairIgnoresLiftedContacts() {
    int first = -1;
    int second = -1;

    const Contact bothDown[2]{contact(0.0), contact(1000.0)};
    QVERIFY(EditorTouchpadFrame::livePair(bothDown, 2, first, second));
    QCOMPARE(first, 0);
    QCOMPARE(second, 1);

    // Both fingers lift in one report: the records stay, their release flags do
    // not, and the frame ends the stroke.
    const Contact bothLifted[2]{contact(0.0, false), contact(1000.0, false)};
    QVERIFY(!EditorTouchpadFrame::livePair(bothLifted, 2, first, second));

    // One finger lifts first: a single remaining contact is cursor motion, not a
    // two-finger gesture.
    const Contact oneLifted[2]{contact(0.0), contact(1000.0, false)};
    QVERIFY(!EditorTouchpadFrame::livePair(oneLifted, 2, first, second));

    // A lifted record beside live ones must not become the gesture's first
    // contact just because it arrived first.
    const Contact mixed[3]{contact(0.0, false), contact(2000.0), contact(3000.0)};
    QVERIFY(EditorTouchpadFrame::livePair(mixed, 3, first, second));
    QCOMPARE(first, 1);
    QCOMPARE(second, 2);
}
