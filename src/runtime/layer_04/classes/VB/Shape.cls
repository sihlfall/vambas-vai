Attribute VB_Vambas_Native = "vb_shape"
Option Explicit
Implements VB.Control
Private VambasTag As String

' VambasShared Graphic Element Visible Bounds Refresh NoWindow NoStyle

Public Property Get Shape() As Integer
Attribute Shape.VB_UserMemId = 0
    Shape = VambasGet(VambasShape)
End Property
Public Property Let Shape(ByVal value As Integer)
Attribute Shape.VB_UserMemId = 0
    VambasSet VambasShape, value
End Property
Public Property Get BackStyle() As Integer
    BackStyle = VambasGet(VambasBackStyle)
End Property
Public Property Let BackStyle(ByVal value As Integer)
    VambasSet VambasBackStyle, value
End Property
Public Property Get BackColor() As Long
    BackColor = VambasGet(VambasBackColor)
End Property
Public Property Let BackColor(ByVal value As Long)
    VambasSet VambasBackColor, value
End Property
Public Property Get FillStyle() As Integer
    FillStyle = VambasGet(VambasFillStyle)
End Property
Public Property Let FillStyle(ByVal value As Integer)
    VambasSet VambasFillStyle, value
End Property
Public Property Get FillColor() As Long
    FillColor = VambasGet(VambasFillColor)
End Property
Public Property Let FillColor(ByVal value As Long)
    VambasSet VambasFillColor, value
End Property

' A Shape has no TabIndex.
Friend Sub VambasLoadFrom(ByVal source As VB.Shape, ByVal tabPosition As Integer)
    VambasClone source
    VambasTag = source.Tag
End Sub
Friend Sub VambasUnload()
    VambasRemove
End Sub
