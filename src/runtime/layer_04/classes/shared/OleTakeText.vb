' An automatic drop inserts the text at the pointer and selects it.
Private Sub VambasTakeDrop(ByVal Data As VB.DataObject, ByRef Effect As Long, ByVal X As Single, ByVal Y As Single, ByVal Dropped As Boolean)
    If Locked Or Not Data.GetFormat(1) Then
        Effect = 0
        Exit Sub
    End If
    Effect = VambasDropEffect(Effect)
    If Effect = 0 Or Not Dropped Then Exit Sub
    Dim position As Long, value As String
    position = VambasDrops.VambasPosition(Me, X, Y)
    If VambasOwnData Then
        VambasOwnDrop = True
        If position >= SelStart And position <= SelStart + SelLength Then
            Effect = 0
            Exit Sub
        End If
    End If
    value = Data.GetData(1)
    If VambasOwnData And Effect = 2 Then
        If position > SelStart Then position = position - SelLength
        SelText = ""
    End If
    SelStart = position
    SelLength = 0
    SelText = value
    SelStart = position
    SelLength = VBA.Len(value)
    SetFocus
End Sub
