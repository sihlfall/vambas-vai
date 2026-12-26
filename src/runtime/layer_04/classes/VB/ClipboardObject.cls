Attribute VB_Vambas_Native = "vb_clipboard"
Option Explicit

Public Sub Clear()
Attribute Clear.VB_Vambas_Native = True
End Sub

Public Function GetFormat(ByVal Format As Integer) As Boolean
Attribute GetFormat.VB_Vambas_Native = True
End Function

Public Function GetText(Optional ByVal Format As Integer = 1) As String
Attribute GetText.VB_Vambas_Native = True
End Function

Public Sub SetText(ByVal Text As String, Optional ByVal Format As Integer = 1)
Attribute SetText.VB_Vambas_Native = True
End Sub

Public Function GetData(Optional ByVal Format As Integer = 0) As VB.StdPicture
    Dim picture As New VB.StdPicture
    VambasReadPicture picture, Format
    Set GetData = picture
End Function

Public Sub SetData(ByVal Data As Object, Optional ByVal Format As Integer = 0)
Attribute SetData.VB_Vambas_Native = True
End Sub

Private Sub VambasReadPicture(ByVal picture As VB.StdPicture, ByVal format As Integer)
Attribute VambasReadPicture.VB_Vambas_Native = True
End Sub
