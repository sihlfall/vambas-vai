Attribute VB_Vambas_Native = "vb_frame"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasUnclipped As Boolean
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Click()
Public Event DblClick()
' VambasShared MouseEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds ToolTip TabIndex Window NoStyle Font Colors Pointer Refresh Help Passive OleDrop OleManual Containers

Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property
Attribute Caption.VB_UserMemId = 0
Public Property Get BorderStyle() As Integer
End Property
Public Property Let BorderStyle(ByVal value As Integer)
End Property
Public Property Get Appearance() As Integer
End Property
Public Property Let Appearance(ByVal value As Integer)
End Property

' Read-only at run time. It changes how much is painted, not what.
Public Property Get ClipControls() As Boolean
    VambasCheck
    ClipControls = Not VambasUnclipped
End Property
Friend Property Let VambasClipControls(ByVal value As Boolean)
    VambasUnclipped = Not value
End Property

' The controls inside source are not copied.
Friend Sub VambasLoadFrom(ByVal source As VB.Frame, ByVal tabPosition As Integer)
    VambasClone source
    OLEDropMode = source.OLEDropMode
    TabIndex = tabPosition
    VambasTag = source.Tag
    VambasWhatsThis = source.WhatsThisHelpID
    VambasUnclipped = Not source.ClipControls
    If Not (source.VambasOwnFont Is Nothing) Then VambasCopyFont Font, source.VambasOwnFont
End Sub
Friend Sub VambasUnload()
    VambasRemove
    Set VambasFont = Nothing
End Sub
