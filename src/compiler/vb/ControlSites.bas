' The site of the UserControl that is created next. VB6 gives a control its site
' and window before Initialize, which takes no arguments. Not an application API.
Option Explicit
Private NextSurface As VB.PictureBox
Private NextName As String
Private NextIndex As Integer
Private NextReference As VB.VBControlExtender

Public Sub VambasPrepareSite(ByVal surface As VB.PictureBox, ByVal name As String, Optional ByVal Index As Integer = -1, Optional ByVal reference As VB.VBControlExtender = Nothing)
    Set NextSurface = surface
    NextName = name
    NextIndex = Index
    Set NextReference = reference
End Sub

' False if the program creates the control without a site.
Public Function VambasTakeSite(ByRef surface As VB.PictureBox, ByRef name As String, ByRef Index As Integer, ByRef reference As VB.VBControlExtender) As Boolean
    If NextSurface Is Nothing Then Exit Function
    Set surface = NextSurface
    name = NextName
    Index = NextIndex
    Set reference = NextReference
    Set NextSurface = Nothing
    Set NextReference = Nothing
    VambasTakeSite = True
End Function
