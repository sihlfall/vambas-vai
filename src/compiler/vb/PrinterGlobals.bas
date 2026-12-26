Option Explicit
Private selectedPrinter As New VB.Printer
Private printerList As New VB.PrintersCollection

Public Property Get Printer() As VB.Printer
    Set Printer = selectedPrinter
End Property

Public Property Set Printer(ByVal value As VB.Printer)
    selectedPrinter.VambasSelect value
End Property

Public Property Get Printers() As VB.PrintersCollection
    Set Printers = printerList
End Property
