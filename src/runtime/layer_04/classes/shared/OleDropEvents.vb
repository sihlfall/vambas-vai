Public Event OLEDragOver(ByRef Data As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single, ByRef State As Integer)
Public Event OLEDragDrop(ByRef Data As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single)
Public Event OLEStartDrag(ByRef Data As VB.DataObject, ByRef AllowedEffects As Long)
Public Event OLEGiveFeedback(ByRef Effect As Long, ByRef DefaultCursors As Boolean)
Public Event OLESetData(ByRef Data As VB.DataObject, ByRef DataFormat As Integer)
Public Event OLECompleteDrag(ByRef Effect As Long)
Private WithEvents VambasDrops As VB.VambasOleSite ' Exists once the control has taken drops or started drags.
Private WithEvents VambasOutgoing As VB.DataObject ' Of a drag that the control has started.
Private VambasOwnData As Boolean ' The drag is automatic and carries what the control shows.
Private VambasOwnDrop As Boolean ' It ended on the control itself.
