Attribute VB_Vambas_Native = "vb_printer"
Option Explicit
Private VambasFont As VB.StdFont
' VambasShared DrawingProperties Scale Font
Private Sub VambasCheck()
End Sub

Friend Sub VambasSelect(ByVal value As VB.Printer)
Attribute VambasSelect.VB_Vambas_Native = True
End Sub

Public Property Get DeviceName() As String
Attribute DeviceName.VB_Vambas_Native = True
End Property

Public Property Get DriverName() As String
Attribute DriverName.VB_Vambas_Native = True
End Property

Public Property Get Port() As String
Attribute Port.VB_Vambas_Native = True
End Property

Public Property Get hDC() As Long
Attribute hDC.VB_Vambas_Native = True
End Property

Public Property Get Width() As Long
Attribute Width.VB_Vambas_Native = True
End Property

Public Property Get Height() As Long
Attribute Height.VB_Vambas_Native = True
End Property

Public Property Get Page() As Integer
Attribute Page.VB_Vambas_Native = True
End Property

' The numbers in these wrappers are those of PrinterSetting in printer.c.
Public Property Get Orientation() As Integer
    Orientation = VambasSetting(0)
End Property
Public Property Let Orientation(ByVal value As Integer)
    VambasSetSetting 0, value
End Property

Public Property Get Copies() As Integer
    Copies = VambasSetting(1)
End Property
Public Property Let Copies(ByVal value As Integer)
    VambasSetSetting 1, value
End Property

Public Property Get PrintQuality() As Integer
    PrintQuality = VambasSetting(2)
End Property
Public Property Let PrintQuality(ByVal value As Integer)
    VambasSetSetting 2, value
End Property

Public Property Get PaperSize() As Integer
    PaperSize = VambasSetting(3)
End Property
Public Property Let PaperSize(ByVal value As Integer)
    VambasSetSetting 3, value
End Property

Public Property Get PaperBin() As Integer
    PaperBin = VambasSetting(4)
End Property
Public Property Let PaperBin(ByVal value As Integer)
    VambasSetSetting 4, value
End Property

Public Property Get ColorMode() As Integer
    ColorMode = VambasSetting(5)
End Property
Public Property Let ColorMode(ByVal value As Integer)
    VambasSetSetting 5, value
End Property

Public Property Get Duplex() As Integer
    Duplex = VambasSetting(6)
End Property
Public Property Let Duplex(ByVal value As Integer)
    VambasSetSetting 6, value
End Property

Public Property Get Zoom() As Integer
    Zoom = VambasSetting(7)
End Property
Public Property Let Zoom(ByVal value As Integer)
    VambasSetSetting 7, value
End Property

Private Function VambasSetting(ByVal setting As Integer) As Integer
Attribute VambasSetting.VB_Vambas_Native = True
End Function

Private Sub VambasSetSetting(ByVal setting As Integer, ByVal value As Integer)
Attribute VambasSetSetting.VB_Vambas_Native = True
End Sub

Public Property Get ForeColor() As Long
Attribute ForeColor.VB_Vambas_Native = True
End Property
Public Property Let ForeColor(ByVal value As Long)
Attribute ForeColor.VB_Vambas_Native = True
End Property

Public Property Get FontTransparent() As Boolean
    FontTransparent = VambasDrawing(12)
End Property
Public Property Let FontTransparent(ByVal value As Boolean)
    VambasSetDrawing 12, value
End Property

Public Property Get TrackDefault() As Boolean
Attribute TrackDefault.VB_Vambas_Native = True
End Property
Public Property Let TrackDefault(ByVal value As Boolean)
Attribute TrackDefault.VB_Vambas_Native = True
End Property

Public Sub VambasDraw(ByVal method As Integer, ByVal flags As Integer, ByVal X1 As Single, ByVal Y1 As Single, ByVal X2 As Single, ByVal Y2 As Single, ByVal color As Long, ByVal startAngle As Single, ByVal endAngle As Single, ByVal aspect As Single)
Attribute VambasDraw.VB_Vambas_Native = True
End Sub

Public Sub PaintPicture(ByVal Picture As Object, ByVal X1 As Single, ByVal Y1 As Single, Optional ByVal Width1 As Variant, Optional ByVal Height1 As Variant, Optional ByVal X2 As Variant, Optional ByVal Y2 As Variant, Optional ByVal Width2 As Variant, Optional ByVal Height2 As Variant, Optional ByVal Opcode As Variant)
Attribute PaintPicture.VB_Vambas_Native = True
End Sub

Private Function VambasDrawing(ByVal field As Integer) As Double
Attribute VambasDrawing.VB_Vambas_Native = True
End Function

Private Sub VambasSetDrawing(ByVal field As Integer, ByVal value As Double)
Attribute VambasSetDrawing.VB_Vambas_Native = True
End Sub

Public Sub [Print]()
    VambasPrint 4, Empty
End Sub

Public Sub VambasPrint(ByVal kind As Integer, ByVal value As Variant)
Attribute VambasPrint.VB_Vambas_Native = True
End Sub

Public Function TextWidth(ByVal Str As String) As Single
Attribute TextWidth.VB_Vambas_Native = True
End Function

Public Function TextHeight(ByVal Str As String) As Single
Attribute TextHeight.VB_Vambas_Native = True
End Function

Public Sub NewPage()
Attribute NewPage.VB_Vambas_Native = True
End Sub

Public Sub EndDoc()
Attribute EndDoc.VB_Vambas_Native = True
End Sub

Public Sub KillDoc()
Attribute KillDoc.VB_Vambas_Native = True
End Sub
