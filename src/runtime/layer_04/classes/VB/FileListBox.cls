Attribute VB_Vambas_Native = "vb_filelistbox"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Click()
Public Event DblClick()
Public Event PathChange()
Public Event PatternChange()
Public Event Scroll()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared MouseEvents FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleDragFiles OleDrag Standard ToolTip Validation Colors Appearance Strings FileItems Font NoStyle

Public Property Get Path() As String
    Path = VambasGetText(3)
End Property
Public Property Let Path(ByVal value As String)
    VambasSetText 3, value
End Property
Public Property Get Pattern() As String
    Pattern = VambasGetText(4)
End Property
Public Property Let Pattern(ByVal value As String)
    VambasSetText 4, value
End Property
Public Property Get FileName() As String
Attribute FileName.VB_UserMemId = 0
    FileName = VambasGetText(5)
End Property
Public Property Let FileName(ByVal value As String)
Attribute FileName.VB_UserMemId = 0
    VambasSetText 5, value
End Property
Public Property Get Archive() As Boolean
    Archive = VambasGet(VambasArchive) <> 0
End Property
Public Property Let Archive(ByVal value As Boolean)
    VambasSet VambasArchive, value
End Property
Public Property Get Hidden() As Boolean
    Hidden = VambasGet(VambasHidden) <> 0
End Property
Public Property Let Hidden(ByVal value As Boolean)
    VambasSet VambasHidden, value
End Property
Public Property Get Normal() As Boolean
    Normal = VambasGet(VambasNormal) <> 0
End Property
Public Property Let Normal(ByVal value As Boolean)
    VambasSet VambasNormal, value
End Property
Public Property Get ReadOnly() As Boolean
    ReadOnly = VambasGet(VambasReadOnlyFiles) <> 0
End Property
Public Property Let ReadOnly(ByVal value As Boolean)
    VambasSet VambasReadOnlyFiles, value
End Property
Public Property Get System() As Boolean
    System = VambasGet(VambasSystem) <> 0
End Property
Public Property Let System(ByVal value As Boolean)
    VambasSet VambasSystem, value
End Property
Public Property Get Selected(ByVal Index As Integer) As Boolean
End Property
Public Property Let Selected(ByVal Index As Integer, ByVal value As Boolean)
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

Friend Sub VambasLoadFrom(ByVal source As VB.FileListBox, ByVal tabPosition As Integer)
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
