package typelib

// MemberDISPID includes standard OLE control properties and methods.
func MemberDISPID(id int32) bool {
	return id >= 0 || id == -4 ||
		id >= -548 && id <= -500 && id != -530 && id != -506 ||
		id >= -555 && id <= -550 || id == -611 || id == -612
}

// EventDISPID allows ordinary IDs and stock OLE control events.
func EventDISPID(id int32) bool {
	return id >= 0 || id >= -610 && id <= -600
}
