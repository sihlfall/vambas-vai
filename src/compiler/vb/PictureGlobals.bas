Option Explicit

Public Function LoadPicture(Optional ByVal FileName As Variant, Optional ByVal Size As Variant, Optional ByVal ColorDepth As Variant, Optional ByVal X As Variant, Optional ByVal Y As Variant) As VB.StdPicture
    Dim loaded As VB.StdPicture, path As String
    Set loaded = New VB.StdPicture
    If Not VBA.IsMissing(FileName) Then
        If VBA.IsNull(FileName) Then VBA.Err.Raise 13
        path = VBA.CStr(FileName)
    End If
    If VBA.Len(path) Then loaded.VambasLoadFile path, VambasOption(Size), VambasOption(ColorDepth), VambasOption(X), VambasOption(Y)
    Set LoadPicture = loaded
End Function

Private Function VambasOption(ByVal value As Variant) As Long
    If Not VBA.IsMissing(value) Then VambasOption = VBA.CLng(value)
End Function
