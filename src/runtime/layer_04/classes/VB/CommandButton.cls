Attribute VB_Vambas_Native = "vb_commandbutton"
Attribute VB_Vambas_ProgID = "Vambas.CommandButton"
Option Explicit
Implements VB.Control
' VB6 surface: https://gist.github.com/wqweto/2ed92644768663e3e218333747d4ae1a
' Empty public bodies bind to typed C runtime calls. Missing operations have
' VB bodies that raise 445 (Object doesn't support this action).
Private VambasTag As String
Private VambasFont As VB.StdFont
Private VambasWhatsThis As Long
Private VambasEmptyMouseIcon As VB.StdPicture

Public Event Click()
' Missing: Forms does not deliver VB drag events or provide VB.Control.
Public Event DragDrop(ByRef Source As Object, ByRef X As Single, ByRef Y As Single)
Public Event DragOver(ByRef Source As Object, ByRef X As Single, ByRef Y As Single, ByRef State As Integer)
' VambasShared MouseEvents FocusEvents OleDropEvents

' VambasShared Element Visible Enabled Bounds ToolTip TabIndex Window Font Pointer Refresh Help Passive OleDrop OleManual

Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal value As String)
End Property

Public Property Get Appearance() As Integer
End Property
Public Property Let Appearance(ByVal value As Integer)
End Property

Public Property Get BackColor() As Long
End Property
Public Property Let BackColor(ByVal value As Long)
End Property

Public Property Get Style() As Integer
End Property
' Read-only at run time. Designer code applies the saved style.
Friend Property Let Style(ByVal value As Integer)
Attribute Style.VB_Vambas_Native = True
End Property

' Missing: Forms has no StdPicture support or graphical button images.
' Picture, DownPicture, DisabledPicture, MouseIcon and DragIcon use Object
' until the shared picture interface is available.
Public Property Get Picture() As Object
    VBA.Err.Raise 445
End Property
Public Property Set Picture(ByVal value As Object)
    VBA.Err.Raise 445
End Property
Public Property Get DownPicture() As Object
    VBA.Err.Raise 445
End Property
Public Property Set DownPicture(ByVal value As Object)
    VBA.Err.Raise 445
End Property
Public Property Get DisabledPicture() As Object
    VBA.Err.Raise 445
End Property
Public Property Set DisabledPicture(ByVal value As Object)
    VBA.Err.Raise 445
End Property

' Missing: Forms does not apply graphical button transparency masks.
Public Property Get MaskColor() As Long
    VBA.Err.Raise 445
End Property
Public Property Let MaskColor(ByVal value As Long)
    VBA.Err.Raise 445
End Property
Public Property Get UseMaskColor() As Boolean
    VBA.Err.Raise 445
End Property
Public Property Let UseMaskColor(ByVal value As Boolean)
    VBA.Err.Raise 445
End Property

Public Property Get Default() As Boolean
End Property
Public Property Let Default(ByVal value As Boolean)
End Property
Public Property Get Cancel() As Boolean
End Property
Public Property Let Cancel(ByVal value As Boolean)
End Property

' VambasShared Validation

' Missing: Forms does not implement VB drag/drop or drag icons.
Public Property Get DragIcon() As Object
    VBA.Err.Raise 445
End Property
Public Property Set DragIcon(ByVal value As Object)
    VBA.Err.Raise 445
End Property
' Default member. Setting Value = True clicks through the native path.
Public Property Get Value() As Boolean
End Property
Public Property Let Value(ByVal value As Boolean)
End Property

Public Sub SetFocus()
End Sub

' Missing: Forms does not start, finish or cancel VB drag operations.
Public Sub Drag(Optional ByVal Action As Variant = 1)
    VBA.Err.Raise 445
End Sub

' Missing: Forms does not display What's This Help.
Public Sub ShowWhatsThis()
    VBA.Err.Raise 445
End Sub

' Missing: hidden VB6 type-library entries; buttons have no item collection.
Public Sub AddItem(ByVal Item As String, Optional ByVal Index As Variant)
    VBA.Err.Raise 445
End Sub
Public Sub RemoveItem(ByVal Index As Integer)
    VBA.Err.Raise 445
End Sub
Public Sub Clear()
    VBA.Err.Raise 445
End Sub

Public Property Get TabStop() As Boolean
End Property
Public Property Let TabStop(ByVal value As Boolean)
End Property

Attribute Value.VB_UserMemId = 0

Friend Sub VambasLoadFrom(ByVal source As VB.CommandButton, ByVal tabPosition As Integer)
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
