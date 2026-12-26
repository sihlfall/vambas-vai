Attribute VB_Vambas_Native = "vb_drivelistbox"
Option Explicit
Implements VB.Control
Private VambasFont As VB.StdFont
' VambasShared Options
Private VambasTag As String
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture
Public Event Change()
Public Event Scroll()
Public Event Validate(ByRef Cancel As Boolean)
' VambasShared FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds TabIndex Window Pointer Refresh Help Passive OleDrop OleManual Standard ToolTip Validation Colors Appearance Strings FileItems Font NoStyle

Public Property Get Drive() As String
Attribute Drive.VB_UserMemId = 0
    Drive = VambasGetText(6)
End Property
Public Property Let Drive(ByVal value As String)
Attribute Drive.VB_UserMemId = 0
    VambasSetText 6, value
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.DriveListBox, ByVal tabPosition As Integer)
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
