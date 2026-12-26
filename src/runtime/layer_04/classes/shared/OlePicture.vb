' Automatic drags and drops of the picture. An icon cannot be dragged.
Private Sub VambasOfferDrag(ByVal Data As VB.DataObject, ByRef Effects As Long)
    Dim image As Object
    Set image = Picture
    If image.[Type] = 1 Then
        Data.SetData image, 2
        Data.SetData image, 8
        Data.SetData image, 9
    ElseIf image.[Type] = 2 Or image.[Type] = 4 Then
        Data.SetData image
    End If
    Effects = 3
End Sub
Private Sub VambasEndMove()
    Set Picture = New VB.StdPicture
End Sub
Private Sub VambasTakeDrop(ByVal Data As VB.DataObject, ByRef Effect As Long, ByVal X As Single, ByVal Y As Single, ByVal Dropped As Boolean)
    Dim kind As Integer
    If Data.GetFormat(14) Then
        kind = 14
    ElseIf Data.GetFormat(3) Then
        kind = 3
    ElseIf Data.GetFormat(8) Then
        kind = 8
    ElseIf Data.GetFormat(2) Then
        kind = 2
    End If
    Effect = VambasDropEffect(Effect)
    If kind = 0 Then Effect = 0
    If Effect = 0 Or Not Dropped Then Exit Sub
    If VambasOwnData Then
        VambasOwnDrop = True
    Else
        Set Picture = Data.GetData(kind)
    End If
End Sub
