Attribute VB_Vambas_Native = "vb_form"
Attribute VB_Vambas_ProgID = "Vambas.Form"
Option Explicit
Private VambasEmptyIcon As New VB.StdPicture
Private VambasEmptyMouseIcon As VB.StdPicture
Private VambasEmptyPicture As New VB.StdPicture
Private VambasImage As New VB.StdPicture
Private VambasFont As VB.StdFont
Public Event CloseRequested()
Public Event Activate()
Public Event Deactivate()
Public Event GotFocus()
Public Event LostFocus()
Public Event MouseMove(Button As Integer, Shift As Integer, X As Single, Y As Single)
Public Event Resize()
Public Event KeyDown(ByRef KeyCode As Integer, ByRef Shift As Integer)
Public Event KeyPress(ByRef KeyAscii As Integer)
Public Event KeyUp(ByRef KeyCode As Integer, ByRef Shift As Integer)
Public Event Click()
Public Event DblClick()
Public Event Paint()
Public Event MouseDown(Button As Integer, Shift As Integer, X As Single, Y As Single)
Public Event MouseUp(Button As Integer, Shift As Integer, X As Single, Y As Single)
Public Event VambasOLETarget(ByVal handle As LongPtr, ByRef Data As VB.DataObject, Effect As Long, Button As Integer, Shift As Integer, X As Single, Y As Single, State As Integer, ByVal Dropped As Boolean)
Friend Sub VambasRaiseResize(ByVal view As Variant)
Attribute VambasRaiseResize.VB_Vambas_Native = True
End Sub
Friend Sub VambasUseVB6WindowClass()
Attribute VambasUseVB6WindowClass.VB_Vambas_Native = True
End Sub
Friend Sub VambasUseMDIFrame()
Attribute VambasUseMDIFrame.VB_Vambas_Native = True
End Sub
Friend Sub VambasUsePageWindow(ByVal Window As LongPtr)
Attribute VambasUsePageWindow.VB_Vambas_Native = True
End Sub
Friend Sub VambasAttachPropertyPage(ByVal Context As LongPtr, ByVal Owner As Object)
Attribute VambasAttachPropertyPage.VB_Vambas_Native = True
End Sub
Friend Sub VambasSiteOwner(ByVal value As Object)
Attribute VambasSiteOwner.VB_Vambas_Native = True
End Sub
Friend Sub VambasFinishLayout()
Attribute VambasFinishLayout.VB_Vambas_Native = True
End Sub
Public Property Get hWnd() As LongPtr
End Property
Public Property Get hDC() As LongPtr
End Property
' VambasShared DrawingProperties Scale Drawing Font
Private Sub VambasCheck()
End Sub
' VambasShared Pointer
Public Property Get ForeColor() As Long
End Property
Public Property Let ForeColor(ByVal value As Long)
End Property
Public Property Get AutoRedraw() As Boolean
End Property
Public Property Let AutoRedraw(ByVal Value As Boolean)
End Property
Public Property Get Appearance() As Integer
End Property
Friend Property Let VambasLoadAppearance(ByVal value As Integer)
Attribute VambasLoadAppearance.VB_Vambas_Native = True
End Property
Public Property Get ShowInTaskbar() As Boolean
End Property
Public Property Let ShowInTaskbar(ByVal value As Boolean)
    VBA.Err.Raise 382
End Property
Friend Property Let VambasLoadShowInTaskbar(ByVal value As Boolean)
Attribute VambasLoadShowInTaskbar.VB_Vambas_Native = True
End Property
Public Property Get Moveable() As Boolean
End Property
Public Property Let Moveable(ByVal value As Boolean)
    VBA.Err.Raise 382
End Property
Friend Property Let VambasLoadMoveable(ByVal value As Boolean)
Attribute VambasLoadMoveable.VB_Vambas_Native = True
End Property
Public Property Get ControlBox() As Boolean
End Property
Public Property Let ControlBox(ByVal value As Boolean)
    VBA.Err.Raise 382
End Property
Friend Property Let VambasLoadControlBox(ByVal value As Boolean)
Attribute VambasLoadControlBox.VB_Vambas_Native = True
End Property
Public Property Get ClipControls() As Boolean
End Property
Public Property Let ClipControls(ByVal value As Boolean)
End Property
Public Property Get NegotiateMenus() As Boolean
    VBA.Err.Raise 393
End Property
Public Property Let NegotiateMenus(ByVal value As Boolean)
    VBA.Err.Raise 382
End Property
Public Property Get HasDC() As Boolean
End Property
Friend Property Let VambasLoadHasDC(ByVal value As Boolean)
Attribute VambasLoadHasDC.VB_Vambas_Native = True
End Property
Public Property Get BorderStyle() As Integer
End Property
Public Property Let BorderStyle(ByVal Value As Integer)
End Property
Public Property Get WindowState() As Integer
End Property
Public Property Let WindowState(ByVal value As Integer)
End Property
Public Property Get OLEDropMode() As Integer
End Property
Public Property Let OLEDropMode(ByVal value As Integer)
End Property
Public Property Get MaxButton() As Boolean
End Property
Public Property Let MaxButton(ByVal Value As Boolean)
End Property
Public Property Get KeyPreview() As Boolean
End Property
Public Property Let KeyPreview(ByVal Value As Boolean)
End Property
Public Property Get StartUpPosition() As Integer
End Property
Public Property Let StartUpPosition(ByVal Value As Integer)
End Property
Public Property Get MinButton() As Boolean
End Property
Public Property Let MinButton(ByVal value As Boolean)
End Property

Public Property Get Icon() As VB.StdPicture
    Set Icon = VambasIcon()
    If Icon Is Nothing Then Set Icon = VambasEmptyIcon
End Property

Private Function VambasIcon() As VB.StdPicture
Attribute VambasIcon.VB_Vambas_Native = True
End Function
Public Property Set Icon(ByVal value As VB.StdPicture)
End Property

Public Property Let Icon(ByVal value As VB.StdPicture)
    Set Icon = value
End Property

Public Property Get Image() As VB.StdPicture
    If Not VambasBindImage(VambasImage) Then
        Dim current As New VB.StdPicture
        VambasBindImage current
        Set VambasImage = current
    End If
    Set Image = VambasImage
End Property
Private Function VambasBindImage(ByVal value As VB.StdPicture) As Boolean
Attribute VambasBindImage.VB_Vambas_Native = True
End Function
Public Property Get Picture() As VB.StdPicture
    Set Picture = VambasPicture()
    If Picture Is Nothing Then Set Picture = VambasEmptyPicture
End Property

Private Function VambasPicture() As VB.StdPicture
Attribute VambasPicture.VB_Vambas_Native = True
End Function
Public Property Set Picture(ByVal value As VB.StdPicture)
End Property

Public Property Let PictureData(ByVal value As String)
    Dim candidate As New VB.StdPicture
    candidate.VambasLoadData value
    Set Picture = candidate
End Property

Public Property Let IconData(ByVal value As String)
    Dim candidate As New VB.StdPicture
    candidate.VambasLoadData value
    Set Icon = candidate
End Property

Public Property Let MouseIconData(ByVal value As String)
    Dim candidate As New VB.StdPicture
    candidate.VambasLoadData value
    Set MouseIcon = candidate
End Property

Public Sub Refresh()
End Sub
' The control with the focus, or Nothing.
Friend Function VambasActiveControl() As Object
Attribute VambasActiveControl.VB_Vambas_Native = True
End Function
Public Function AddMenu() As VB.Menu
    Dim child As New VB.Menu
    AttachChild child
    Set AddMenu = child
End Function
Public Property Get Caption() As String
End Property
Public Property Let Caption(ByVal Value As String)
End Property
Public Property Get BackColor() As Long
End Property
Public Property Let BackColor(ByVal Value As Long)
End Property
Public Property Get Enabled() As Boolean
End Property
Public Property Let Enabled(ByVal value As Boolean)
End Property
Public Property Get Visible() As Boolean
End Property
Public Property Let Visible(ByVal Value As Boolean)
End Property
Public Property Get Left() As Long
End Property
Public Property Let Left(ByVal Value As Long)
End Property
Public Property Get Top() As Long
End Property
Public Property Let Top(ByVal Value As Long)
End Property
Public Property Get Width() As Long
End Property
Public Property Let Width(ByVal Value As Long)
End Property
Public Property Get Height() As Long
End Property
Public Property Let Height(ByVal Value As Long)
End Property
Public Sub Move(ByVal Left As Single, Optional ByVal Top As Variant, Optional ByVal Width As Variant, Optional ByVal Height As Variant)
    Dim y As Single, cx As Single, cy As Single, count As Integer
    count = 1
    If Not VBA.IsMissing(Top) Then count = 2
    If Not VBA.IsMissing(Width) Then
        If count <> 2 Then VBA.Err.Raise 448
        count = 3
    End If
    If Not VBA.IsMissing(Height) Then
        If count <> 3 Then VBA.Err.Raise 448
        count = 4
    End If
    If count >= 2 Then y = VBA.CSng(Top)
    If count >= 3 Then cx = VBA.CSng(Width)
    If count >= 4 Then cy = VBA.CSng(Height)
    VambasMove Left, y, cx, cy, count
End Sub
Private Sub VambasMove(ByVal Left As Single, ByVal Top As Single, ByVal Width As Single, ByVal Height As Single, ByVal count As Integer)
Attribute VambasMove.VB_Vambas_Native = True
End Sub
Public Property Get ClientWidth() As Long
End Property
Public Property Let ClientWidth(ByVal Value As Long)
End Property
Public Property Get ClientHeight() As Long
End Property
Public Property Let ClientHeight(ByVal Value As Long)
End Property
Public Function AddButton() As VB.CommandButton
    Dim child As New VB.CommandButton
    AttachChild child
    Set AddButton = child
End Function
Public Function AddLabel() As VB.Label
    Dim child As New VB.Label
    AttachChild child
    Set AddLabel = child
End Function
Public Function AddImage() As VB.Image
    Dim child As New VB.Image
    AttachChild child
    Set AddImage = child
End Function
Friend Function AddTimer() As VB.Timer
    Dim child As New VB.Timer
    AttachChild child
    Set AddTimer = child
End Function
Friend Function AddPictureBox() As VB.PictureBox
    Dim child As New VB.PictureBox
    AttachChild child
    Set AddPictureBox = child
End Function
Public Sub Show()
End Sub
Public Sub Hide()
End Sub
Public Sub Close()
End Sub
Public Sub PumpEvents()
End Sub
Public Sub Run()
End Sub
Friend Sub VambasShowForm(ByVal modal As Boolean, ByVal owner As VB.NativeForm)
Attribute VambasShowForm.VB_Vambas_Native = True
End Sub
Friend Function VambasOwnedBy(ByVal owner As VB.NativeForm) As Boolean
Attribute VambasOwnedBy.VB_Vambas_Native = True
End Function

Friend Sub AttachChild(ByVal child As Object)
Attribute AttachChild.VB_Vambas_Native = True
End Sub
