//%attributes = {}
// The lessons: title, text and steps. Resources/lessons.json holds them.
#DECLARE() : Collection
return JSON Parse(File("/RESOURCES/lessons.json").getText())
