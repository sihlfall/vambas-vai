Attribute VB_Vambas_Native = "vb_listbox"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Click()
Public Event DblClick()
Public Event ItemCheck(ByRef Item As Integer)
Public Event Scroll()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared MouseEvents FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleDragItems OleDrag Standard ToolTip Validation Colors Appearance Strings Text Items Font

Public Property Get Selected(ByVal Index As Integer) As Boolean
End Property
Public Property Let Selected(ByVal Index As Integer, ByVal value As Boolean)
End Property
Public Property Get SelCount() As Integer
    SelCount = VambasGet(VambasSelCount)
End Property
Public Property Get Style() As Integer
    Style = VambasGet(VambasStyle)
End Property
Public Property Let Style(ByVal value As Integer)
    VambasReadOnly "Style"
End Property
Friend Property Let VambasLoadStyle(ByVal value As Integer)
    VambasDesign VambasStyle, value
End Property
Public Property Get MultiSelect() As Integer
    MultiSelect = VambasGet(VambasSelect)
End Property
Public Property Let MultiSelect(ByVal value As Integer)
    VambasReadOnly "MultiSelect"
End Property
Friend Property Let VambasLoadMultiSelect(ByVal value As Integer)
    VambasDesign VambasSelect, value
End Property
Public Property Get Columns() As Integer
    Columns = VambasGet(VambasColumns)
End Property
Public Property Let Columns(ByVal value As Integer)
    VambasSet VambasColumns, value
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.ListBox, ByVal tabPosition As Integer)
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
