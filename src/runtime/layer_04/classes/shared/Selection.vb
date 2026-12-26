Public Property Get SelText() As String
    SelText = VambasGetText(2)
End Property
Public Property Let SelText(ByVal value As String)
    VambasSetText 2, value
End Property
Public Property Get SelStart() As Long
    SelStart = VambasGet(VambasSelStart)
End Property
Public Property Let SelStart(ByVal value As Long)
    VambasSet VambasSelStart, value
End Property
Public Property Get SelLength() As Long
    SelLength = VambasGet(VambasSelLength)
End Property
Public Property Let SelLength(ByVal value As Long)
    VambasSet VambasSelLength, value
End Property
Public Property Get Locked() As Boolean
    Locked = VambasGet(VambasLocked) <> 0
End Property
Public Property Let Locked(ByVal value As Boolean)
    VambasSet VambasLocked, value
End Property
