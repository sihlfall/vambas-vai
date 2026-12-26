Attribute VB_Vambas_Native = "vb_textbox"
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
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared MouseEvents FocusEvents OleDropEvents

' VambasShared NoStyle Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleDragText OleTakeText OleDrag Standard ToolTip Validation Colors Appearance Strings Text Selection Font

Public Property Get MaxLength() As Long
    MaxLength = VambasGet(VambasMaxLength)
End Property
Public Property Let MaxLength(ByVal value As Long)
    VambasSet VambasMaxLength, value
End Property
Public Property Get PasswordChar() As String
    If VambasGet(VambasPassword) <> 0 Then PasswordChar = VBA.ChrW$(VambasGet(VambasPassword))
End Property
Public Property Let PasswordChar(ByVal value As String)
    VambasCheck
    If VBA.Len(value) > 1 Then VBA.Err.Raise 380
    If VBA.Len(value) = 0 Then
        VambasSet VambasPassword, 0
    Else
        VambasSet VambasPassword, VBA.AscW(value) And &HFFFF&
    End If
End Property
Public Property Get Alignment() As Integer
    Alignment = VambasGet(VambasAlignment)
End Property
Public Property Let Alignment(ByVal value As Integer)
    VambasSet VambasAlignment, value
End Property
Public Property Get BorderStyle() As Integer
    BorderStyle = VambasGet(VambasBorder)
End Property
Public Property Let BorderStyle(ByVal value As Integer)
    VambasSet VambasBorder, value
End Property
Public Property Get MultiLine() As Boolean
    MultiLine = VambasGet(VambasMulti) <> 0
End Property
Public Property Let MultiLine(ByVal value As Boolean)
    VambasReadOnly "MultiLine"
End Property
Friend Property Let VambasLoadMultiLine(ByVal value As Boolean)
    VambasDesign VambasMulti, value
End Property
Public Property Get ScrollBars() As Integer
    ScrollBars = VambasGet(VambasBars)
End Property
Public Property Let ScrollBars(ByVal value As Integer)
    VambasReadOnly "ScrollBars"
End Property
Friend Property Let VambasLoadScrollBars(ByVal value As Integer)
    VambasDesign VambasBars, value
End Property
Public Property Get HideSelection() As Boolean
    HideSelection = VambasGet(VambasHides) <> 0
End Property
Public Property Let HideSelection(ByVal value As Boolean)
    VambasReadOnly "HideSelection"
End Property
Friend Property Let VambasLoadHideSelection(ByVal value As Boolean)
    VambasDesign VambasHides, value
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.TextBox, ByVal tabPosition As Integer)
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
