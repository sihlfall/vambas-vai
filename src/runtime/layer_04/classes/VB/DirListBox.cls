Attribute VB_Vambas_Native = "vb_dirlistbox"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Change()
Public Event Click()
Public Event Scroll()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared MouseEvents FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleDragFolders OleDrag Standard ToolTip Validation Colors Appearance Strings FileItems Font NoStyle

Public Property Get Path() As String
Attribute Path.VB_UserMemId = 0
    Path = VambasGetText(3)
End Property
Public Property Let Path(ByVal value As String)
Attribute Path.VB_UserMemId = 0
    VambasSetText 3, value
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.DirListBox, ByVal tabPosition As Integer)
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
