package io.prism.pocket

import androidx.compose.foundation.*
import androidx.compose.foundation.gestures.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.*
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import android.content.SharedPreferences
import org.json.JSONArray

val names=listOf("Burgundy Noir","Amethyst Smoke","Espresso Glass","Graphite Frost","Obsidian","Ivory Mist","Lavender Pearl","Moss & Stone")
fun glass(id:Int): ColorScheme{
    val p=arrayOf(
        listOf(0xff190f16,0xff34202b,0xfff4ebe8,0xfff2ac9f),
        listOf(0xff171421,0xff322b43,0xfff1eafa,0xffc8aff6),
        listOf(0xff1d1410,0xff3b2b23,0xfffaefdf,0xffefba84),
        listOf(0xff16171a,0xff2c3035,0xfff0f2f5,0xffc8d2de),
        listOf(0xff060607,0xff101012,0xfffafafa,0xffe4e4ed),
        listOf(0xfffbf7f1,0xfff4e8dc,0xff39222a,0xff933b54),
        listOf(0xfff8f7fc,0xffebe8f4,0xff302945,0xff675394),
        listOf(0xff171c18,0xff2c352c,0xfff0efdf,0xffc8d5a3)
    )[id].map{Color(it)}
    return (if(id in 5..6)lightColorScheme() else darkColorScheme()).copy(
        primary=p[3],background=p[0],surface=p[1],onBackground=p[2],onSurface=p[2],onPrimary=p[0],
        onSurfaceVariant=p[2].copy(alpha=.78f),outline=p[3].copy(alpha=.55f))
}

@Composable fun Sketch(storage:SharedPreferences){
    var pen by remember{mutableStateOf(true)}
    var origin by remember{mutableStateOf(Offset.Zero)}
    var scale by remember{mutableFloatStateOf(1f)}
    val paths=remember{
        val a=JSONArray(storage.getString("strokes","[]"))
        mutableStateListOf<List<Offset>>().apply{
            for(i in 0 until a.length()){
                val p=a.getJSONArray(i)
                add((0 until p.length() step 2).map{Offset(p.getDouble(it).toFloat(),p.getDouble(it+1).toFloat())})
            }
        }
    }
    val redo=remember{mutableStateListOf<List<Offset>>()}
    fun save(){
        val a=JSONArray()
        paths.forEach { points->val p=JSONArray();points.forEach{p.put(it.x.toDouble());p.put(it.y.toDouble())};a.put(p) }
        storage.edit().putString("strokes",a.toString()).apply()
    }
    Row{
        TextButton(onClick={pen=!pen}){Text(if(pen)"Pan / zoom" else "Draw")}
        TextButton(enabled=paths.isNotEmpty(),onClick={redo.add(paths.removeAt(paths.lastIndex));save()}){Text("Undo")}
        TextButton(enabled=redo.isNotEmpty(),onClick={paths.add(redo.removeAt(redo.lastIndex));save()}){Text("Redo")}
    }
    val c=MaterialTheme.colorScheme
    val draft=remember{mutableStateListOf<Offset>()}
    Surface(shape=RoundedCornerShape(22.dp),border=BorderStroke(1.dp,c.outline)){
        Canvas(Modifier.fillMaxWidth().height(350.dp).pointerInput(pen){
            if(pen)detectDragGestures(
                onDragStart={draft.clear();draft.add((it-origin)/scale)},
                onDragEnd={paths.add(draft.toList());draft.clear();redo.clear();save()},
                onDragCancel={draft.clear()}
            ){event,_->event.consume();draft.add((event.position-origin)/scale)}
            else detectTransformGestures{center,move,zoom,_->
                val updated=(scale*zoom).coerceIn(.2f,6f)
                origin=center-(center-origin)*(updated/scale)+move;scale=updated
            }
        }){
            val gap=maxOf(24f,54f*scale)
            var x=origin.x%gap
            while(x<size.width){
                var y=origin.y%gap
                while(y<size.height){drawCircle(c.primary.copy(alpha=.24f),2f,Offset(x,y));y+=gap}
                x+=gap
            }
            fun draw(points:List<Offset>){for(i in 1 until points.size)drawLine(c.primary,points[i-1]*scale+origin,points[i]*scale+origin,5f*scale,StrokeCap.Round)}
            paths.forEach{draw(it)};draw(draft)
        }
    }
}
