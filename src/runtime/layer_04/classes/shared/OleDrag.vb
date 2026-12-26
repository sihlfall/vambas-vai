Public Property Get OLEDragMode() As Integer
    VambasCheck
    If Not (VambasDrops Is Nothing) Then OLEDragMode = VambasDrops.VambasDragMode(Me)
End Property
Public Property Let OLEDragMode(ByVal value As Integer)
    VambasCheck
    If value < 0 Or value > 1 Then VBA.Err.Raise 380
    If VambasDrops Is Nothing And value = 0 Then Exit Property
    VambasUseDrops
    VambasDrops.VambasSetDragMode Me, value
End Property
