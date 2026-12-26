' An automatic drag of the selected text.
Private Sub VambasOfferDrag(ByVal Data As VB.DataObject, ByRef Effects As Long)
    Effects = 3
    If Locked Then Effects = 1
    If VambasGet(VambasStyle) = 2 Then Exit Sub ' A list has no selected text.
    If SelLength > 0 Then Data.SetData SelText, 1
End Sub
Private Sub VambasEndMove()
    If Not Locked Then SelText = ""
End Sub
