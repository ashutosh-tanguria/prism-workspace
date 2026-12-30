// Authoring data has no references to GTK. Content uses points and explicit pages.
enum { DOCUMENT, SLIDES, ART, SHEET };
static const char *kinds[]={"Document","Presentation","Artboard","Spreadsheet",NULL};
static const char *layouts[]={"A4","Letter","Widescreen","Standard 4:3","Square","A3","A5","Legal",NULL};
static const int sizes[][2]={{595,842},{612,792},{960,540},{800,600},{800,800},{842,1191},{420,595},{612,1008}};
static const char *papers[]={"Porcelain","Ivory","Burgundy","Midnight","Forest","Ruled","Dot grid",NULL};
static const char*inks[]={"#222837","#352726","#fff5ee","#f4f6ff","#f3f7eb","#252239","#222838"};
static const char*fills[]={"#ffffff","#fbf5e9","#461f31","#18223c","#173c37","#fffefb","#f6f4ef"};
static const char*tones[]={"#355899","#914638","#ffbea0","#9bbaff","#b4ebbf","#376f81","#80416a"};
static const char *fonts[]={"Sans","Serif","Monospace",NULL};
static int integer(J*x,const char*k){return json_object_get_int(field(x,k));}
static J*new_page(const char*body,int paper){
 J*p=json_object_new_object();setj(p,"body",js(body));setj(p,"notes",js(""));setj(p,"paper",jd(paper));setj(p,"font",jd(0));setj(p,"layers",json_object_new_array());setj(p,"cells",json_object_new_object());return p;}
static J*project(int kind,int layout,const char*body,int paper){
 J*o=json_object_new_object(),*pages=json_object_new_array();setj(o,"prism",jd(1));setj(o,"kind",jd(kind));setj(o,"layout",jd(layout));setj(o,"pages",pages);push(pages,new_page(body,paper));return o;}
static gboolean bounded_text(J*o,const char*k,int max){
 J*v=field(o,k);return json_object_is_type(v,json_type_string)&&json_object_get_string_len(v)<=max&&g_utf8_validate(str(o,k),json_object_get_string_len(v),NULL);}
static gboolean numeric(J*o,const char*k,double lo,double hi){
 J*v=field(o,k);return (json_object_is_type(v,json_type_double)||json_object_is_type(v,json_type_int))&&val(o,k)>=lo&&val(o,k)<=hi;}
static gboolean valid_project(J*root){
 if(!numeric(root,"prism",1,1)||!numeric(root,"kind",0,3)||!numeric(root,"layout",0,7))return FALSE;
 J*pages=field(root,"pages");if(!json_object_is_type(pages,json_type_array)||!len(pages)||len(pages)>100)return FALSE;
 for(size_t i=0;i<len(pages);i++){J*p=at(pages,i);J*layers=field(p,"layers"),*cells=field(p,"cells");
 if(!bounded_text(p,"body",65536)||!bounded_text(p,"notes",16384)||!numeric(p,"paper",0,6)||!numeric(p,"font",0,2)||!json_object_is_type(layers,json_type_array)||len(layers)>64||!json_object_is_type(cells,json_type_object))return FALSE;
 json_object_object_foreach(cells,k,v){if(!bounded_text(cells,k,1024))return FALSE;}
 for(size_t j=0;j<len(layers);j++){J*l=at(layers,j);if(integer(l,"type")==4&&(!numeric(l,"pw",1,1024)||!numeric(l,"ph",1,1024)||!bounded_text(l,"pixels",5600000)))return FALSE;if(!numeric(l,"x",-1200,1200)||!numeric(l,"y",-1200,1200)||!numeric(l,"w",1,1600)||!numeric(l,"h",1,1600)||!numeric(l,"type",0,4)||!bounded_text(l,"text",4096))return FALSE;}}
 return TRUE;}
static const char*templates[]={"Blank","Report","Research paper","Assignment","Résumé","Technical guide","Proposal","Lab report","Meeting notes","Letter","Invoice","Newsletter","Notebook","Invitation","Certificate","Pitch deck",NULL};
static const char*starters[]={
 "",
 "# Project report\nQuarterly review   /   01\n\n## Executive summary\n**Decision requested**  •  State the question in one sentence.\n\n## Findings\n- Evidence\n- Implications\n\n## Next steps\nOwner    /    Target date",
 "# Research title\nAuthor    ·    Institution\n\n## Abstract\nResearch question, approach and principal finding.\n\n## Introduction\n\n## Methods\n\n## Results\n\n## References\n1. ",
 "# Assignment title\nCourse number   /   Student   /   Date\n\n## Question 01\n\n## Response\n\n## Sources",
 "# Your name\nDiscipline     /     Location     /     Email\n\n## Experience\n**Role, organization**     ·     Dates\n- Outcome and scope\n\n## Selected work\n\n## Education\n\n## Skills",
 "# Technical guide\nVersion 1.0\n\n## Overview\n\n## Prerequisites\n- \n\n## Procedure\n1. \n\n## Verification\n\n## Troubleshooting",
 "# Project proposal\nPrepared for   /   Prepared by\n\n## Opportunity\n\n## Scope\n\n## Deliverables\n- \n\n## Timeline and cost\n\n## Approval",
 "# Lab report\nName   /   Date   /   Group\n\n## Objective\n\n## Method\n\n## Observations\n\n## Analysis\n\n## Conclusion",
 "# Meeting notes\nDate   /   Participants\n\n## Agenda\n- \n\n## Decisions\n\n## Action items\n[ ] Task    /    Owner    /    Due",
 "**Sender**\nAddress\nDate\n\nRecipient\nAddress\n\n## Subject\nDear recipient,\n\n\nSincerely,\nName",
 "# Invoice\nNumber   /   Issue date   /   Due date\n\n## Bill to\nClient name and address\n\n## Services\nDescription      Quantity      Rate      Amount\n\n**Total due**\n\n## Payment details",
 "# Field notes\nIssue 01    /    Month\n\n## In this issue\n- \n\n## From the editor\n\n## Coming next",
 "# Notebook\nDate    /    Topic\n\n## Observations\n\n\n## Questions",
 "## YOU ARE INVITED\n\n# Open studio\n\nFriday  /  6 pm\nVenue and address\n\n**RSVP**   Contact",
 "## CERTIFICATE OF ACHIEVEMENT\n\n# Recipient name\n\nAwarded in recognition of\n\n**Achievement**\n\nDate    /    Presented by",
 "## PROJECT PROPOSAL\n\n# A better way to work\n\nThe opportunity, the idea and the next step."};
