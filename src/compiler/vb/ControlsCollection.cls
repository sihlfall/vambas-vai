Option Explicit
Private items As New VBA.Collection
Private positions As New VBA.Collection
Private groups As VBA.Collection

Public Property Get Count() As Integer
    Count = items.Count
End Property

' Reading the default member without an index raises 450, as in VB6.
Public Property Get Item(Optional ByVal index As Variant) As Object
Attribute Item.VB_UserMemId = 0
    Dim position As Long
    If VBA.IsMissing(index) Then VBA.Err.Raise 450
    If VBA.VarType(index) = vbString Then
        position = NamedPosition(index)
        If position < 0 Then
            Set Item = NamedGroup(index)
            Exit Property
        End If
    Else
        position = VBA.CLng(index)
        If position < 0 Or position >= items.Count Then VBA.Err.Raise 9
        position = position + 1
    End If
    Set Item = items(position)
End Property

Private Function NamedGroup(ByVal index As Variant) As Object
    If groups Is Nothing Then VBA.Err.Raise 13
    On Error GoTo missing
    Set NamedGroup = groups(index)
    Exit Function
missing:
    If VBA.Err.Number = 5 Then VBA.Err.Raise 13
    VBA.Err.Raise VBA.Err.Number, VBA.Err.Source, VBA.Err.Description, VBA.Err.HelpFile, VBA.Err.HelpContext
End Function

Private Function NamedPosition(ByVal index As Variant) As Long
    On Error GoTo missing
    NamedPosition = positions(index)
    Exit Function
missing:
    If VBA.Err.Number = 5 Then VBA.Err.Raise 730
    VBA.Err.Raise VBA.Err.Number, VBA.Err.Source, VBA.Err.Description, VBA.Err.HelpFile, VBA.Err.HelpContext
End Function

Public Property Get Walk() As IUnknown
Attribute Walk.VB_UserMemId = -4
    Set Walk = items.[_NewEnum]
End Property

Friend Sub VambasRegister(ByVal control As VB.Control, ByVal hasIndex As Boolean, ByVal firstNamed As Boolean)
    items.Add control
    If Not firstNamed Then Exit Sub
    If hasIndex Then
        positions.Add -1, control.Name
    Else
        positions.Add items.Count, control.Name
    End If
End Sub

' Controls that Load creates follow all others, so named positions stay valid.
Friend Sub VambasAppend(ByVal control As VB.Control)
    items.Add control
End Sub

Friend Sub VambasRemove(ByVal control As VB.Control)
    Dim position As Long
    For position = items.Count To 1 Step -1
        If items(position) Is control Then
            items.Remove position
            Exit Sub
        End If
    Next
End Sub

' The TabIndex of an added control: the number of controls that have one.
Friend Function VambasNextTabIndex() As Integer
    Dim control As Object, current As Long
    On Error Resume Next
    For Each control In items
        current = -1
        current = control.TabIndex
        If current >= 0 Then VambasNextTabIndex = VambasNextTabIndex + 1
    Next
End Function

Friend Sub VambasRegisterGroup(ByVal name As String, ByVal group As Object)
    If groups Is Nothing Then Set groups = New VBA.Collection
    groups.Add group, name
End Sub
