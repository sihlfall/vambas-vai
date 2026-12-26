
' Members of every control. The class declares VambasTag.
Public Property Get Name() As String
End Property
Public Property Get Index() As Integer
End Property
Public Property Get Tag() As String
    VambasCheck
    Tag = VambasTag
End Property
Public Property Let Tag(ByVal value As String)
    VambasCheck
    VambasTag = value
End Property
Public Property Get Container() As Object
End Property
Public Property Set Container(ByVal value As Object)
End Property
' The form or UserControl whose designer declares the control. It is an Object
' because the form interface depends on designer expansion.
Public Property Get Parent() As Object
End Property

Friend Sub VambasIdentify(ByVal value As String, ByVal arrayIndex As Integer)
Attribute VambasIdentify.VB_Vambas_Native = True
End Sub
' Raises 340 if the control is an array element that is not loaded.
Private Sub VambasCheck()
Attribute VambasCheck.VB_Vambas_Native = True
End Sub

' Control array elements. A missing element is a reference that raises 340.
Friend Sub VambasUseMissing(ByVal sibling As VambasSelf, ByVal arrayIndex As Integer)
Attribute VambasUseMissing.VB_Vambas_Native = True
End Sub
Friend Property Get VambasIndex() As Integer
Attribute VambasIndex.VB_Vambas_Native = True
End Property
Private Sub VambasClone(ByVal source As VambasSelf)
Attribute VambasClone.VB_Vambas_Native = True
End Sub
Private Sub VambasRemove()
Attribute VambasRemove.VB_Vambas_Native = True
End Sub

Private Property Get Control_Name() As String
    Control_Name = Name
End Property
Private Property Get Control_Index() As Integer
    Control_Index = Index
End Property
Private Property Get Control_Container() As Object
    Set Control_Container = Container
End Property
Private Property Set Control_Container(ByVal value As Object)
    Set Container = value
End Property
