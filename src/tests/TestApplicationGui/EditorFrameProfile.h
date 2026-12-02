#ifndef EDITORFRAMEPROFILE_H
#define EDITORFRAMEPROFILE_H

class PianoRollCanvasItem;
class QJsonObject;
class QString;

void recordEditorFrameProfile(PianoRollCanvasItem &canvas, const QString &path, int clipLength,
                              QJsonObject workload);

#endif
