Attribute VB_Vambas_Native = "vb_optionbutton"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Click()
Public Event DblClick()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared MouseEvents FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleManual Standard ToolTip Validation Colors Appearance Font

Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property
Public Property Get Value() As Boolean
Attribute Value.VB_UserMemId = 0
    Value = VambasGet(VambasValue) <> 0
End Property
Public Property Let Value(ByVal value As Boolean)
Attribute Value.VB_UserMemId = 0
    VambasSet VambasValue, value
End Property
Public Property Get Alignment() As Integer
    Alignment = VambasGet(VambasAlignment)
End Property
Public Property Let Alignment(ByVal value As Integer)
    VambasSet VambasAlignment, value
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

Friend Sub VambasLoadFrom(ByVal source As VB.OptionButton, ByVal tabPosition As Integer)
    VambasClone source
    OLEDropMode = source.OLEDropMode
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
