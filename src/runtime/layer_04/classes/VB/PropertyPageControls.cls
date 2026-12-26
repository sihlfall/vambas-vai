Option Explicit
Private Items As New VBA.Collection
Private Root As VB.NativeForm
Private Factory As VB.VambasPageControlFactory

Friend Sub VambasAttach(ByVal surface As VB.NativeForm, ByVal controlFactory As VB.VambasPageControlFactory)
    Set Root = surface
    Set Factory = controlFactory
End Sub

Friend Sub VambasRegister(ByVal name As String, ByVal control As Object)
    Items.Add control, name
End Sub

Public Property Get Count() As Integer
    Count = Items.Count
End Property

Public Property Get Item(ByVal index As Variant) As Object
Attribute Item.VB_UserMemId = 0
    If VBA.VarType(index) = vbString Then
        Set Item = Items(index)
    Else
        Set Item = Items(VBA.CLng(index) + 1)
    End If
End Property

Public Property Get Walk() As IUnknown
Attribute Walk.VB_UserMemId = -4
    Set Walk = Items.[_NewEnum]
End Property

Private Function Contains(ByVal value As Object) As Boolean
    Dim control As Object
    For Each control In Items
        If control Is value Then
            Contains = True
            Exit Function
        End If
    Next
End Function

Public Function Add(ByVal ProgID As String, ByVal name As String, Optional ByVal Container As Variant) As Object
    If Root Is Nothing Then VBA.Err.Raise 91
    If VBA.Len(name) = 0 Then VBA.Err.Raise 5
    Dim control As Object
    On Error Resume Next
    Set control = Items(name)
    On Error GoTo 0
    If Not (control Is Nothing) Then VBA.Err.Raise 727

    Dim site As New VB.PictureBox, target As Object
    site.Visible = False
    If Not VBA.IsMissing(Container) Then Set target = Container
    If target Is Nothing Then
        Root.AttachChild site
    ElseIf TypeOf target Is VB.VambasPropertyPageHost Then
        Dim page As VB.VambasPropertyPageHost
        Set page = target
        If Not (page.Surface Is Root) Then VBA.Err.Raise 5
        Root.AttachChild site
    ElseIf TypeOf target Is VB.Frame And Contains(target) Then
        Dim frame As VB.Frame
        Set frame = target
        frame.AttachChild site
    ElseIf TypeOf target Is VB.PictureBox And Contains(target) Then
        Dim picture As VB.PictureBox
        Set picture = target
        picture.AttachChild site
    Else
        VBA.Err.Raise 5
    End If
    Set control = Factory.Create(ProgID, site, name)
    VambasRegister name, control
    Set Add = control
End Function
