' An automatic drag of the selected items as lines of text.
Private Sub VambasOfferDrag(ByVal Data As VB.DataObject, ByRef Effects As Long)
    Dim i As Long, count As Long, value As String
    For i = 0 To ListCount - 1
        If Selected(i) Then
            If count > 0 Then value = value & VBA.vbCrLf
            value = value & List(i)
            count = count + 1
        End If
    Next i
    If count > 0 Then Data.SetData value, 1
    Effects = 1
End Sub
Private Sub VambasEndMove()
End Sub
Private Sub VambasTakeDrop(ByVal Data As VB.DataObject, ByRef Effect As Long, ByVal X As Single, ByVal Y As Single, ByVal Dropped As Boolean)
End Sub
