package stdlib

var fileSystemFunctions = [...]Function{
	{ID: FreeFile, Call: TypedCall, Module: "FileSystem", Name: "FreeFile", Result: Type{Kind: TypeInteger}, Parameters: []Parameter{optional("RangeNumber", Literal{})}, Section: "6.1.2.5.1.7"},
	{ID: EOF, Call: SnapshotCall, Module: "FileSystem", Name: "EOF", Result: Type{Kind: TypeBoolean}, Parameters: []Parameter{{Name: "FileNumber", Type: Type{Kind: TypeInteger}}}, Section: "6.1.2.5.1.3"},
	{ID: Seek, Call: SnapshotCall, Module: "FileSystem", Name: "Seek", Result: Type{Kind: TypeLong}, Parameters: []Parameter{{Name: "FileNumber", Type: Type{Kind: TypeInteger}}}, Section: "6.1.2.5.1.10"},
	{ID: LOF, Call: SnapshotCall, Module: "FileSystem", Name: "LOF", Result: Type{Kind: TypeLong}, Parameters: []Parameter{{Name: "FileNumber", Type: Type{Kind: TypeInteger}}}, Section: "6.1.2.5.1.9"},
	{ID: Loc, Call: SnapshotCall, Module: "FileSystem", Name: "Loc", Result: Type{Kind: TypeLong}, Parameters: []Parameter{{Name: "FileNumber", Type: Type{Kind: TypeInteger}}}, Section: "6.1.2.5.1.8"},
	{ID: FileAttr, Call: SnapshotCall, Module: "FileSystem", Name: "FileAttr", Result: Type{Kind: TypeLong}, Parameters: []Parameter{{Name: "FileNumber", Type: Type{Kind: TypeInteger}}, {Name: "ReturnType", Type: Type{Kind: TypeInteger}, Optional: true, Default: number("1")}}, Section: "6.1.2.5.1.4"},
	{ID: FileLen, Call: SnapshotCall, Module: "FileSystem", Name: "FileLen", Result: Type{Kind: TypeLong}, Parameters: []Parameter{{Name: "PathName", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.1.6"},
	{ID: FileDateTime, Call: SnapshotCall, Module: "FileSystem", Name: "FileDateTime", Result: Type{Kind: TypeVariant}, Parameters: []Parameter{{Name: "PathName", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.1.5"},
	{ID: GetAttr, Call: SnapshotCall, Module: "Interaction", Name: "GetAttr", Result: Type{Kind: TypeLong}, Parameters: []Parameter{{Name: "PathName", Type: Type{Kind: TypeString}}}, Section: "6.1.2.8.1.8"},
	{ID: CurDir, Call: SnapshotCall, Module: "FileSystem", Name: "CurDir", Result: Type{Kind: TypeVariant}, Parameters: []Parameter{optional("Drive", Literal{})}, Section: "6.1.2.5.1.1"},
	{ID: CurDirString, Call: SnapshotCall, Module: "FileSystem", Name: "CurDir$", Result: Type{Kind: TypeString}, Parameters: []Parameter{optional("Drive", Literal{})}, Section: "6.1.2.5.1.1"},
	{ID: Dir, Call: SnapshotCall, Module: "FileSystem", Name: "Dir", Result: Type{Kind: TypeString}, Parameters: []Parameter{optional("PathName", Literal{}), {Name: "Attributes", Type: Type{Kind: TypeLong}, Optional: true, Default: number("0")}}, Section: "6.1.2.5.1.2"},
	{ID: ChDir, Call: SnapshotCall, Module: "FileSystem", Name: "ChDir", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "Path", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.2.1"},
	{ID: ChDrive, Call: SnapshotCall, Module: "FileSystem", Name: "ChDrive", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "Drive", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.2.2"},
	{ID: FileCopy, Call: SnapshotCall, Module: "FileSystem", Name: "FileCopy", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "Source", Type: Type{Kind: TypeString}}, {Name: "Destination", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.2.3"},
	{ID: Kill, Call: SnapshotCall, Module: "FileSystem", Name: "Kill", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "PathName", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.2.4"},
	{ID: MkDir, Call: SnapshotCall, Module: "FileSystem", Name: "MkDir", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "Path", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.2.5"},
	{ID: RmDir, Call: SnapshotCall, Module: "FileSystem", Name: "RmDir", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "Path", Type: Type{Kind: TypeString}}}, Section: "6.1.2.5.2.6"},
	{ID: SetAttr, Call: SnapshotCall, Module: "FileSystem", Name: "SetAttr", Result: Type{Kind: TypeVoid}, Parameters: []Parameter{{Name: "PathName", Type: Type{Kind: TypeString}}, {Name: "Attributes", Type: Type{Kind: TypeLong}}}, Section: "6.1.2.5.2.7"},
}
