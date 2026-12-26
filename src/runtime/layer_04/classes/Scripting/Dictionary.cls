Attribute VB_Vambas_ProgID = "Scripting.Dictionary"
Attribute VB_Vambas_Native = "dictionary"
Attribute VB_Vambas_MissingArgumentError = 450
Option Explicit
Public Sub Add(ByRef Key As Variant, ByRef Item As Variant)
End Sub
Public Function Exists(ByRef Key As Variant) As Boolean
Attribute Exists.VB_Vambas_MethodGet = True
End Function
Public Property Get Item(ByRef Key As Variant) As Variant
Attribute Item.VB_Vambas_MethodGet = True
Attribute Item.VB_UserMemId = 0
End Property
Public Property Let Item(ByRef Key As Variant, ByRef Item As Variant)
Attribute Item.VB_UserMemId = 0
End Property
Public Property Set Item(ByRef Key As Variant, ByRef Item As Variant)
Attribute Item.VB_UserMemId = 0
End Property
Public Property Let Key(ByRef Key As Variant, ByRef Item As Variant)
End Property
Public Property Get Count() As Long
End Property
Public Sub Remove(ByRef Key As Variant)
End Sub
Public Sub RemoveAll()
End Sub
Public Function Keys() As Variant
Attribute Keys.VB_Vambas_MethodGet = True
End Function
Public Function Items() As Variant
Attribute Items.VB_Vambas_MethodGet = True
End Function
Public Property Get CompareMode() As Long
End Property
Public Property Let CompareMode(ByRef Compare As Variant)
End Property
Public Property Get [_NewEnum]() As Object
Attribute [_NewEnum].VB_UserMemId = -4
End Property
