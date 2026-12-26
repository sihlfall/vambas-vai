Option Explicit
Private items As New VBA.Collection
Public Property Get Count() As Long
Count = items.Count
End Property
' Reading the default member without an index raises 450, as in VB6.
Public Property Get Item(Optional ByVal index As Variant) As VB.Form
If VBA.IsMissing(index) Then VBA.Err.Raise 450
If index < 0 Or index >= items.Count Then VBA.Err.Raise 9
Set Item = items(index + 1)
End Property
Attribute Item.VB_UserMemId = 0
Public Property Get Walk() As IUnknown
Set Walk = items.[_NewEnum]
End Property
Attribute Walk.VB_UserMemId = -4
Public Sub VambasRegister(ByVal instance As Object)
Dim current As Object
For Each current In items
 If current Is instance Then Exit Sub
Next
items.Add instance
End Sub
Public Sub VambasUnregister(ByVal instance As Object)
Dim current As Object, index As Long
index = 1
For Each current In items
 If current Is instance Then
  items.Remove index
  Exit Sub
 End If
 index = index + 1
Next
End Sub
