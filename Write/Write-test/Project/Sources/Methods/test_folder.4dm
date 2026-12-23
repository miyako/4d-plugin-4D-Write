//%attributes = {"invisible":true,"preemptive":"capable"}
// The repository's View folder. (fk database folder alone has no parent.)
#DECLARE() : 4D.Folder
return Folder(Folder(fk database folder).platformPath; fk platform path).parent
