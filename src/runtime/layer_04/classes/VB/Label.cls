Attribute VB_Vambas_Native = "vb_label"
Option Explicit
Implements VB.Control
Private VambasEmptyMouseIcon As VB.StdPicture
Private VambasFont As VB.StdFont
Private VambasWhatsThis As Long
Private VambasTag As String
Public Event Click()
Public Event DblClick()
Public Event Change()
' VambasShared MouseEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds ToolTip TabIndex NoWindow NoStyle Font Colors Pointer Refresh Passive OleDrop OleManual

Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property

Attribute Caption.VB_UserMemId = 0

Public Property Get Alignment() As Integer
End Property
Public Property Let Alignment(ByVal value As Integer)
End Property

Public Property Get AutoSize() As Boolean
End Property
Public Property Let AutoSize(ByVal value As Boolean)
End Property

Public Property Get BackStyle() As Integer
End Property
Public Property Let BackStyle(ByVal value As Integer)
End Property

Public Property Get BorderStyle() As Integer
End Property
Public Property Let BorderStyle(ByVal value As Integer)
End Property

Public Property Get UseMnemonic() As Boolean
End Property
Public Property Let UseMnemonic(ByVal value As Boolean)
End Property

Public Property Get WordWrap() As Boolean
End Property
Public Property Let WordWrap(ByVal value As Boolean)
End Property

Friend Sub VambasLoadFrom(ByVal source As VB.Label, ByVal tabPosition As Integer)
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
