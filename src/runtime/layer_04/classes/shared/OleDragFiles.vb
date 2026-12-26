' An automatic drag of the selected files.
Private Sub VambasOfferDrag(ByVal Data As VB.DataObject, ByRef Effects As Long)
    Dim i As Long, folder As String
    folder = Path
    If VBA.Right$(folder, 1) <> "\" And VBA.Right$(folder, 1) <> "/" Then folder = folder & "\"
    For i = 0 To ListCount - 1
        If Selected(i) Then Data.Files.Add folder & List(i)
    Next i
    If Data.Files.Count > 0 Then Data.SetData , 15
    Effects = 1
End Sub
Private Sub VambasEndMove()
End Sub
Private Sub VambasTakeDrop(ByVal Data As VB.DataObject, ByRef Effect As Long, ByVal X As Single, ByVal Y As Single, ByVal Dropped As Boolean)
End Sub
