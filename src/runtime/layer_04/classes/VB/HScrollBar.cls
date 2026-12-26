Attribute VB_Vambas_Native = "vb_hscrollbar"
Option Explicit
Implements VB.Control
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Change()
Public Event Scroll()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared FocusEvents

' VambasShared NoStyle Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive Standard Validation

Public Property Get Min() As Integer
    Min = VambasGet(VambasMin)
End Property
Public Property Let Min(ByVal value As Integer)
    VambasSet VambasMin, value
End Property
Public Property Get Max() As Integer
    Max = VambasGet(VambasMax)
End Property
Public Property Let Max(ByVal value As Integer)
    VambasSet VambasMax, value
End Property
Public Property Get SmallChange() As Integer
    SmallChange = VambasGet(VambasSmallChange)
End Property
Public Property Let SmallChange(ByVal value As Integer)
    VambasSet VambasSmallChange, value
End Property
Public Property Get LargeChange() As Integer
    LargeChange = VambasGet(VambasLargeChange)
End Property
Public Property Let LargeChange(ByVal value As Integer)
    VambasSet VambasLargeChange, value
End Property
Public Property Get Value() As Integer
Attribute Value.VB_UserMemId = 0
    Value = VambasGet(VambasValue)
End Property
Public Property Let Value(ByVal value As Integer)
Attribute Value.VB_UserMemId = 0
    VambasSet VambasValue, value
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.HScrollBar, ByVal tabPosition As Integer)
    VambasClone source
    TabIndex = tabPosition
    VambasTag = source.Tag
    VambasWhatsThis = source.WhatsThisHelpID
End Sub
Friend Sub VambasUnload()
    VambasRemove
End Sub
