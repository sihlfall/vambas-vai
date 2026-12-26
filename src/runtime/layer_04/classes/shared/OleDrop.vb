
' Drops on the control, and drags that it starts. The class includes OleDropEvents
' with their events, and OleManual or another part that knows the automatic modes:
' VambasOfferDrag, VambasEndMove and VambasTakeDrop. How those work:
' llvm/audits/data-object/2026-12-25-vb6-wine.
Public Property Get OLEDropMode() As Integer
    VambasCheck
    If Not (VambasDrops Is Nothing) Then OLEDropMode = VambasDrops.VambasMode(Me)
End Property
Public Property Let OLEDropMode(ByVal value As Integer)
    VambasCheck
    If VambasDrops Is Nothing Then
        If value = 0 Then Exit Property
        VambasUseDrops
    End If
    VambasDrops.VambasSetMode Me, value
End Property
Private Sub VambasUseDrops()
    If VambasDrops Is Nothing Then Set VambasDrops = New VB.VambasOleSite
End Sub
Private Sub VambasDrops_Target(ByVal handle As LongPtr, ByRef Current As VB.DataObject, ByRef Effect As Long, ByRef Button As Integer, ByRef Shift As Integer, ByRef X As Single, ByRef Y As Single, ByRef State As Integer, ByVal Dropped As Boolean)
    If Current Is Nothing Then
        Set Current = New VB.DataObject
        Current.VambasAdopt handle
    End If
    Dim Data As VB.DataObject
    Set Data = Current
    If VambasDrops.VambasMode(Me) = 2 Then
        VambasTakeDrop Data, Effect, X, Y, Dropped
    ElseIf Dropped Then
        RaiseEvent OLEDragDrop(Data, Effect, Button, Shift, X, Y)
    Else
        RaiseEvent OLEDragOver(Data, Effect, Button, Shift, X, Y, State)
    End If
End Sub

Public Sub OLEDrag()
    VambasCheck
    VambasUseDrops
    VambasStartDrag
End Sub
Private Sub VambasDrops_Start()
    VambasStartDrag
End Sub
Private Sub VambasStartDrag()
    If Not (VambasOutgoing Is Nothing) Then VBA.Err.Raise 5
    On Error GoTo failed
    Dim Data As VB.DataObject, Effects As Long, Effect As Long
    Set VambasOutgoing = New VB.DataObject
    Set Data = VambasOutgoing
    VambasOwnData = VambasDrops.VambasDragMode(Me) = 1
    VambasOwnDrop = False
    If VambasOwnData Then VambasOfferDrag Data, Effects
    RaiseEvent OLEStartDrag(Data, Effects)
    If VambasDrops.VambasDrag(Me, Data, Effects, Effect) Then
        If VambasOwnData And Not VambasOwnDrop And (Effect And 2) <> 0 Then VambasEndMove
        RaiseEvent OLECompleteDrag(Effect)
    End If
    VambasOutgoing.VambasEnd
    Set VambasOutgoing = Nothing
    VambasOwnData = False
    Exit Sub
failed:
    Dim number As Long, origin As String, description As String, help As String, context As Long
    number = VBA.Err.Number: origin = VBA.Err.Source: description = VBA.Err.Description
    help = VBA.Err.HelpFile: context = VBA.Err.HelpContext
    If Not (VambasOutgoing Is Nothing) Then VambasOutgoing.VambasEnd
    Set VambasOutgoing = Nothing
    VambasOwnData = False
    VBA.Err.Raise number, origin, description, help, context
End Sub
Private Sub VambasOutgoing_VambasRequest(ByRef Format As Integer)
    Dim Data As VB.DataObject
    Set Data = VambasOutgoing.VambasForRequest
    RaiseEvent OLESetData(Data, Format)
End Sub
Private Sub VambasDrops_Feedback(ByRef Effect As Long, ByRef DefaultCursors As Boolean)
    RaiseEvent OLEGiveFeedback(Effect, DefaultCursors)
End Sub
' An automatic drop moves if the source allows it. The keys make no difference.
Private Function VambasDropEffect(ByVal allowed As Long) As Long
    If (allowed And 2) <> 0 Then
        VambasDropEffect = 2
    ElseIf (allowed And 1) <> 0 Then
        VambasDropEffect = 1
    End If
End Function
