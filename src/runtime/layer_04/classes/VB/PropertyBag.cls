Attribute VB_Vambas_Native = "vb_propertybag"
Option Explicit

Public Function ReadProperty(ByVal name As String, Optional ByVal defaultValue As Variant) As Variant
    On Error GoTo absent
    If VBA.IsObject(VambasRead(name)) Then
        Set ReadProperty = VambasRead(name)
    Else
        ReadProperty = VambasRead(name)
    End If
    Exit Function
absent:
    If VBA.Err.Number <> 5 Then VBA.Err.Raise VBA.Err.Number, VBA.Err.Source, VBA.Err.Description, VBA.Err.HelpFile, VBA.Err.HelpContext
    If VBA.IsMissing(defaultValue) Then VBA.Err.Raise 327
    If VBA.IsObject(defaultValue) Then
        Set ReadProperty = defaultValue
    Else
        ReadProperty = defaultValue
    End If
    VBA.Err.Clear
End Function

Friend Sub VambasAdd(ByVal name As String, ByVal value As Variant)
    Attribute VambasAdd.VB_Vambas_Native = True
End Sub

Public Sub WriteProperty(ByVal name As String, ByVal value As Variant, Optional ByVal defaultValue As Variant)
    If Not VBA.IsMissing(defaultValue) Then
        If MatchesDefault(value, defaultValue) Then
            VambasRemove name
            Exit Sub
        End If
    End If
    VambasWrite name, value
End Sub

Public Property Get Contents() As Variant
End Property

Public Property Let Contents(ByVal value As Variant)
End Property

Friend Function VambasBytes(ByVal hex As String) As Variant
    Attribute VambasBytes.VB_Vambas_Native = True
End Function

Friend Function VambasPicture(ByVal hex As String) As Variant
    Attribute VambasPicture.VB_Vambas_Native = True
End Function

Private Function VambasRead(ByVal name As String) As Variant
    Attribute VambasRead.VB_Vambas_Native = True
End Function

Private Sub VambasWrite(ByVal name As String, ByVal value As Variant)
    Attribute VambasWrite.VB_Vambas_Native = True
End Sub

Private Sub VambasRemove(ByVal name As String)
    Attribute VambasRemove.VB_Vambas_Native = True
End Sub

Private Function MatchesDefault(ByVal value As Variant, ByVal fallback As Variant) As Boolean
    If VBA.VarType(value) <> VBA.VarType(fallback) Then Exit Function
    If VBA.IsArray(value) Then Exit Function
    If VBA.IsObject(value) Then
        MatchesDefault = value Is fallback
    ElseIf VBA.IsNull(value) Then
        MatchesDefault = True
    Else
        MatchesDefault = value = fallback
    End If
End Function
