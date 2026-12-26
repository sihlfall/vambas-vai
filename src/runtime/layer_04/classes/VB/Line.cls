Attribute VB_Vambas_Native = "vb_line"
Option Explicit
Implements VB.Control
Private VambasTag As String

' VambasShared Graphic Element Refresh NoWindow NoStyle

Public Property Get Visible() As Boolean
Attribute Visible.VB_UserMemId = 0
End Property
Public Property Let Visible(ByVal value As Boolean)
Attribute Visible.VB_UserMemId = 0
End Property
' The ends are in the units of the container, also in a designer file.
Public Property Get X1() As Single
    X1 = VambasEnd(0)
End Property
Public Property Let X1(ByVal value As Single)
    VambasEnd(0) = value
End Property
Public Property Get Y1() As Single
    Y1 = VambasEnd(1)
End Property
Public Property Let Y1(ByVal value As Single)
    VambasEnd(1) = value
End Property
Public Property Get X2() As Single
    X2 = VambasEnd(2)
End Property
Public Property Let X2(ByVal value As Single)
    VambasEnd(2) = value
End Property
Public Property Get Y2() As Single
    Y2 = VambasEnd(3)
End Property
Public Property Let Y2(ByVal value As Single)
    VambasEnd(3) = value
End Property
Private Property Get VambasEnd(ByVal which As Integer) As Single
Attribute VambasEnd.VB_Vambas_Native = True
End Property
Private Property Let VambasEnd(ByVal which As Integer, ByVal value As Single)
Attribute VambasEnd.VB_Vambas_Native = True
End Property

' A Line has no TabIndex.
Friend Sub VambasLoadFrom(ByVal source As VB.Line, ByVal tabPosition As Integer)
    VambasClone source
    VambasTag = source.Tag
End Sub
Friend Sub VambasUnload()
    VambasRemove
End Sub
