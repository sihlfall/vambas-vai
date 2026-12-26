Attribute VB_Vambas_Native = "vb_combobox"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Change()
Public Event Click()
Public Event DblClick()
Public Event DropDown()
Public Event Scroll()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleDragText OleTakeNone OleDrag Standard ToolTip Validation Colors Appearance Strings Text Selection Items Font

Public Property Get Style() As Integer
    Style = VambasGet(VambasStyle)
End Property
Public Property Let Style(ByVal value As Integer)
    VambasReadOnly "Style"
End Property
Friend Property Let VambasLoadStyle(ByVal value As Integer)
    VambasDesign VambasStyle, value
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.ComboBox, ByVal tabPosition As Integer)
    VambasClone source
    OLEDropMode = source.OLEDropMode
    OLEDragMode = source.OLEDragMode
    TabIndex = tabPosition
    VambasTag = source.Tag
    VambasWhatsThis = source.WhatsThisHelpID
    If Not (source.VambasOwnFont Is Nothing) Then VambasCopyFont Font, source.VambasOwnFont
End Sub
Friend Sub VambasUnload()
    VambasRemove
    Set VambasFont = Nothing
End Sub
Private Property Get Control_Style() As Integer
    Control_Style = Style
End Property
