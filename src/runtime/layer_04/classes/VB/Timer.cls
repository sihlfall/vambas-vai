Attribute VB_Vambas_Native = "vb_timer"
Option Explicit
Implements VB.Control
Private VambasTag As String
Public Event Timer()

Public Property Get Enabled() As Boolean
Attribute Enabled.VB_UserMemId = 0
End Property
Public Property Let Enabled(ByVal value As Boolean)
End Property
Public Property Get Interval() As Long
End Property
Public Property Let Interval(ByVal value As Long)
End Property
Public Property Get Parent() As Object
End Property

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
Private Sub VambasCheck()
Attribute VambasCheck.VB_Vambas_Native = True
End Sub

Friend Sub VambasIdentify(ByVal value As String, ByVal arrayIndex As Integer)
Attribute VambasIdentify.VB_Vambas_Native = True
End Sub

' Control array elements. A missing element is a reference that raises 340.
Friend Sub VambasUseMissing(ByVal sibling As VB.Timer, ByVal arrayIndex As Integer)
Attribute VambasUseMissing.VB_Vambas_Native = True
End Sub
Friend Property Get VambasIndex() As Integer
Attribute VambasIndex.VB_Vambas_Native = True
End Property
Private Sub VambasClone(ByVal source As VB.Timer)
Attribute VambasClone.VB_Vambas_Native = True
End Sub
Private Sub VambasRemove()
Attribute VambasRemove.VB_Vambas_Native = True
End Sub
Friend Sub VambasLoadFrom(ByVal source As VB.Timer, ByVal tabPosition As Integer)
    VambasClone source
    VambasTag = source.Tag
End Sub
Friend Sub VambasUnload()
    VambasRemove
    VambasTag = ""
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
