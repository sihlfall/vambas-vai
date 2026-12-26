
' Drag and drop and right-to-left layout are not implemented for this control.
' These properties accept only the values that need neither.
' The class declares VambasWhatsThis.
Public Property Get DragMode() As Integer
    VambasCheck
End Property
Public Property Let DragMode(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 1 Then VBA.Err.Raise 380
    If value <> 0 Then VBA.Err.Raise 445
End Property
' VB6 also keeps False on a system without right-to-left support.
Public Property Get RightToLeft() As Boolean
    VambasCheck
End Property
Public Property Let RightToLeft(ByVal value As Boolean)
    VambasCheck
End Property
Public Property Get WhatsThisHelpID() As Long
    VambasCheck
    WhatsThisHelpID = VambasWhatsThis
End Property
Public Property Let WhatsThisHelpID(ByVal value As Long)
    VambasCheck
    VambasWhatsThis = value
End Property
