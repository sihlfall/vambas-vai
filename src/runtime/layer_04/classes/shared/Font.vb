
' The class declares VambasFont. If the project refers to stdole, the compiler replaces
' "As VB.StdFont" by its class and "= New VB.StdFont" by VB.VambasNewOLEFont().
Public Property Get Font() As VB.StdFont
    VambasCheck
    If VambasFont Is Nothing Then
        Dim candidate As VB.StdFont
        Set candidate = New VB.StdFont
        VambasBindFont candidate
        Set VambasFont = candidate
    End If
    Set Font = VambasFont
End Property
' The object is shared, so that changing it later changes this control, too.
Public Property Set Font(ByVal value As Object)
    VambasCheck
    If value Is Nothing Then VBA.Err.Raise 380
    Dim candidate As VB.StdFont
    Set candidate = value
    ' Creates the default font first, so that this one counts as a change.
    If VambasFont Is Nothing Then Set VambasFont = Font
    VambasBindFont candidate
    Set VambasFont = candidate
End Property
Private Sub VambasCopyFont(ByVal target As Object, ByVal source As Object)
    target.Name = source.Name
    target.Size = source.Size
    target.Charset = source.Charset
    target.Weight = source.Weight
    target.Italic = source.Italic
    target.Underline = source.Underline
    target.Strikethrough = source.Strikethrough
End Sub
Private Sub VambasBindFont(ByVal value As VB.StdFont)
Attribute VambasBindFont.VB_Vambas_Native = True
End Sub
Friend Property Get VambasOwnFont() As VB.StdFont
    Set VambasOwnFont = VambasFont
End Property
Public Property Get FontName() As String
    FontName = Font.Name
End Property
Public Property Let FontName(ByVal value As String)
    Dim installed As New VB.StdFont
    installed.VambasChooseName value
    Font.Name = installed.Name
End Property
Public Property Get FontSize() As Single
    FontSize = Font.Size
End Property
Public Property Let FontSize(ByVal value As Single)
    Font.Size = value
End Property
Public Property Get FontBold() As Boolean
    FontBold = Font.Bold
End Property
Public Property Let FontBold(ByVal value As Boolean)
    Font.Bold = value
End Property
Public Property Get FontItalic() As Boolean
    FontItalic = Font.Italic
End Property
Public Property Let FontItalic(ByVal value As Boolean)
    Font.Italic = value
End Property
Public Property Get FontUnderline() As Boolean
    FontUnderline = Font.Underline
End Property
Public Property Let FontUnderline(ByVal value As Boolean)
    Font.Underline = value
End Property
Public Property Get FontStrikethru() As Boolean
    FontStrikethru = Font.Strikethrough
End Property
Public Property Let FontStrikethru(ByVal value As Boolean)
    Font.Strikethrough = value
End Property
