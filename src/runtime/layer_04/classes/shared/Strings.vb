' Which text: 1 is all of it, 2 the selected part, 3 the path, 4 the pattern,
' 5 the file name and 6 the drive. See enum UiFileText.
Private Function VambasGetText(ByVal which As Integer) As String
Attribute VambasGetText.VB_Vambas_Native = True
End Function
Private Sub VambasSetText(ByVal which As Integer, ByVal value As String)
Attribute VambasSetText.VB_Vambas_Native = True
End Sub
