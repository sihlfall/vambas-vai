Attribute VB_Vambas_Native = "vb_menu"
Option Explicit
Implements VB.Control
Public Event Click()
Public Function AddMenu() As VB.Menu
    Dim child As New VB.Menu
    AttachChild child
    Set AddMenu = child
End Function
Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property
Public Property Get Visible() As Boolean
End Property
Public Property Let Visible(ByVal value As Boolean)
End Property
Public Property Get Enabled() As Boolean
End Property
Public Property Let Enabled(ByVal value As Boolean)
End Property
Public Property Get Checked() As Boolean
End Property
Public Property Let Checked(ByVal value As Boolean)
End Property

Friend Sub AttachChild(ByVal child As Object)
Attribute AttachChild.VB_Vambas_Native = True
End Sub

Public Property Get Name() As String
End Property
Public Property Get Index() As Integer
End Property

Friend Sub VambasIdentify(ByVal value As String, ByVal arrayIndex As Integer)
Attribute VambasIdentify.VB_Vambas_Native = True
End Sub

' Control array elements. A missing element is a reference that raises 340.
Friend Sub VambasUseMissing(ByVal sibling As VB.Menu, ByVal arrayIndex As Integer)
Attribute VambasUseMissing.VB_Vambas_Native = True
End Sub
Friend Property Get VambasIndex() As Integer
Attribute VambasIndex.VB_Vambas_Native = True
End Property
Private Sub VambasClone(ByVal source As VB.Menu)
Attribute VambasClone.VB_Vambas_Native = True
End Sub
Private Sub VambasRemove()
Attribute VambasRemove.VB_Vambas_Native = True
End Sub
Private Sub VambasPlace(ByVal neighbor As VB.Menu, ByVal before As Boolean)
Attribute VambasPlace.VB_Vambas_Native = True
End Sub
Friend Sub VambasLoadFrom(ByVal source As VB.Menu, ByVal neighbor As VB.Menu, ByVal before As Boolean)
    VambasClone source
    VambasPlace neighbor, before
End Sub
Friend Sub VambasUnload()
    VambasRemove
End Sub

Private Property Get Control_Name() As String
    Control_Name = Name
End Property
Private Property Get Control_Index() As Integer
    Control_Index = Index
End Property
Private Property Get Control_Enabled() As Boolean
    Control_Enabled = Enabled
End Property
Private Property Let Control_Enabled(ByVal value As Boolean)
    Enabled = value
End Property
Private Property Get Control_hWnd() As LongPtr
    VBA.Err.Raise 438
End Property
Private Property Get Control_Style() As Integer
    VBA.Err.Raise 438
End Property

Private Property Get Control_Container() As Object
    VBA.Err.Raise 438
End Property
Private Property Set Control_Container(ByVal value As Object)
    VBA.Err.Raise 438
End Property
