#ifndef EDITORFRAMEPROFILE_H
#define EDITORFRAMEPROFILE_H

class PianoRollRhiWidget;
class QJsonObject;
class QString;

void recordEditorFrameProfile(PianoRollRhiWidget &canvas, const QString &path, int clipLength,
                              QJsonObject workload);

#endif
