Attribute VB_Name = "OLEFonts"
Option Explicit

' Creates the font of a form or control in a program that refers to stdole.
Public Function VambasNewOLEFont() As VB.StdFont
    Dim defaults As New VB.StdFont
    Dim candidate As New VambasOLEFontClass
    candidate.Name = defaults.Name
    candidate.Size = defaults.Size
    candidate.Charset = defaults.Charset
    candidate.Weight = defaults.Weight
    Set VambasNewOLEFont = candidate
End Function
