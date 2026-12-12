#ifndef PIANOROLLCOORD_H
#define PIANOROLLCOORD_H

class PianoRollCoord {
public:
    PianoRollCoord() = delete;

    // Rows are counted from the highest key. A boundary belongs to the row below it.
    static int keyForRow(double row);
    static double keyIndexToSceneY(double index, double keyHeight);
    static double sceneYToKeyIndexDouble(double y, double keyHeight);
    static double keyIndexToCenterY(double index, double keyHeight);
    static double centerYToKeyIndex(double y, double keyHeight);
    static int sceneYToKeyIndexInt(double y, double keyHeight);
};

#endif // PIANOROLLCOORD_H
