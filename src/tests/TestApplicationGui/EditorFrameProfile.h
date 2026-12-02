#ifndef EDITORFRAMEPROFILE_H
#define EDITORFRAMEPROFILE_H

class PianoRollRhiWidget;
class QString;

void recordEditorFrameProfile(PianoRollRhiWidget &canvas, const QString &path, int noteCount,
                              int clipLength);

#endif
