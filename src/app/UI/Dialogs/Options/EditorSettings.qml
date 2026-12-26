pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Options

OptionsForm {
    id: form
    readonly property OptionsCatalog catalog: OptionsCatalog {}
    sections: catalog.bind(1, [
        {rows: {
            generalNotePreview: {key: Setting.NotePreview, kind: OptionsForm.Toggle},
            appearanceGhostNotes: {key: Setting.Ghost, kind: OptionsForm.Toggle},
            appearanceShowTimeLane: {key: Setting.Time, kind: OptionsForm.Toggle},
            appearanceShowTempoLane: {key: Setting.Tempo, kind: OptionsForm.Toggle},
            appearanceShowMeterLane: {key: Setting.Meter, kind: OptionsForm.Toggle}
        }},
        {rows: {
            generalSingingLanguage: {key: Setting.SingingLanguage, kind: OptionsForm.Choice},
            generalDefaultLyric: {key: Setting.Lyric, kind: OptionsForm.Text}
        }},
        {rows: {
            generalDrawWithFinger: {key: Setting.FingerDraw, kind: OptionsForm.Toggle}
        }},
        {rows: {
            appearancePageTurnAnimation: {key: Setting.PageTurnAnimation, kind: OptionsForm.Choice},
            appearancePageTurnRatio: {key: Setting.PageTurnRatio, kind: OptionsForm.Choice}
        }}
    ])
}
