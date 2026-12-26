' VB6 takes the automatic mode, but such a drag fails.
Private Sub VambasOfferDrag(ByVal Data As VB.DataObject, ByRef Effects As Long)
    VBA.Err.Raise 5
End Sub
Private Sub VambasEndMove()
End Sub
Private Sub VambasTakeDrop(ByVal Data As VB.DataObject, ByRef Effect As Long, ByVal X As Single, ByVal Y As Single, ByVal Dropped As Boolean)
End Sub
